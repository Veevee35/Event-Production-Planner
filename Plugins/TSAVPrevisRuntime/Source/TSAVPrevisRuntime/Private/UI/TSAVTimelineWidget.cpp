// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVTimelineWidget.h"
#include "Blocking/TSAVPerformer.h"
#include "Interaction/TSAVPlayerController.h"
#include "Timeline/TSAVTimeline.h"
#include "UI/TSAVCalculation.h"
#include "UI/TSAVDialogStyle.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVTimelineWidget)

namespace TSAVTimelineUI
{
	using FCue = FTSAVTimelineCue;
	using EType = ETSAVCueType;
	static const FLinearColor Ink(.009f,.016f,.029f), Surface(.021f,.037f,.059f), Pane(.035f,.056f,.081f),
		Key(.069f,.108f,.15f), White(.9f,.95f,1.f), Muted(.46f,.59f,.71f), Mint(.08f,.84f,.67f),
		Amber(1.f,.57f,.16f), Blue(.2f,.66f,1.f), Lilac(.74f,.47f,1.f);
	static const FLinearColor Colors[]={Mint,Amber,Blue,Lilac};
	static const TCHAR* Titles[]={TEXT("Audio"),TEXT("Lighting"),TEXT("Video"),TEXT("MIDI out")};
	static constexpr int32 CueLanes=UE_ARRAY_COUNT(Titles), CastPageSize=3;
	using FTrack=FTSAVPerformerTrack;

	static const FTrack* Performer(const UTSAVTimeline* Show,FGuid Id)
	{
		return Show->GetData().Performers.FindByPredicate([Id](const FTrack& Track){return Track.Id==Id;});
	}
	static const FTSAVCameraTrack* CameraTrack(const UTSAVTimeline* Show,FGuid Id)
	{
		return Show->GetData().CameraTracks.FindByPredicate([Id](const FTSAVCameraTrack& Track){return Track.Id==Id;});
	}
	// A single page of movement lanes can include both performers and cameras.
	// The painter needs only bounds and labels, never copies of the key arrays.
	static int32 MotionCount(const UTSAVTimeline* Show)
	{
		const auto& Data=Show->GetData();
		return Data.Performers.Num()+Data.CameraTracks.Num();
	}
	static int32 MotionIndex(const UTSAVTimeline* Show,FGuid Id)
	{
		const auto& Data=Show->GetData();
		const auto Match=[Id](const auto& Track){return Track.Id==Id;};
		const int32 Actor=Data.Performers.IndexOfByPredicate(Match);
		if(Actor!=INDEX_NONE)return Actor;
		const int32 Camera=Data.CameraTracks.IndexOfByPredicate(Match);
		return Camera==INDEX_NONE?INDEX_NONE:Data.Performers.Num()+Camera;
	}
	struct FMotionRow
	{
		FGuid Id;
		const FString& Name;
		FLinearColor Tint;
		bool bCamera, bRecorded;
		double Begin, End;
		template<class T>
		FMotionRow(const T& Track,FLinearColor Color,bool Camera)
			: Id(Track.Id),Name(Track.Name),Tint(Color),bCamera(Camera),bRecorded(!Track.Keys.IsEmpty()),
			  Begin(bRecorded?Track.Keys[0].Seconds:0.),End(bRecorded?Track.Keys.Last().Seconds:0.) {}
	};
	static FMotionRow MotionAt(const UTSAVTimeline* Show,int32 Index)
	{
		const auto& Data=Show->GetData();
		if(Data.Performers.IsValidIndex(Index))
		{
			const auto& Track=Data.Performers[Index];
			return FMotionRow(Track,ATSAVPerformer::TrackColor(Track.ColorIndex),false);
		}
		return FMotionRow(Data.CameraTracks[Index-Data.Performers.Num()],Blue,true);
	}
	template<class T>
	static FString TakeLength(const T& Track)
	{
		if(Track.Keys.IsEmpty())return TEXT("No take");
		int32 Takes=0;
		for(const auto& Sample:Track.Keys)if(Sample.bCut)++Takes;
		if(Takes>1)return FString::Printf(TEXT("%d takes"),Takes);
		return FString::Printf(TEXT("%.1f s"),Track.Keys.Last().Seconds-Track.Keys[0].Seconds);
	}

	static const FSlateBrush* Solid() {return FCoreStyle::Get().GetBrush("WhiteBrush");}
	static FSlateFontInfo Font(int32 Points,bool bBold=true){return FCoreStyle::GetDefaultFontStyle(bBold?"Bold":"Regular",Points);}
	static FText Txt(const FString& Value){return FText::FromString(Value);}
	static FString Number(double Value){return FString::SanitizeFloat(Value,0);}
	static double Fps(UTSAVTimeline* Show){return Show->Rate()==2997 ? 30000./1001. : double(Show->Rate());}
	static FString RateName(int32 Rate){return Rate==2997 ? TEXT("29.97 DF") : FString::Printf(TEXT("%d fps"),Rate);}
	static FString MidiAction(const FString& Action)
	{
		if(Action==TEXT("CC"))return TEXT("Control change");
		if(Action==TEXT("Program"))return TEXT("Program change");
		return TEXT("Note");
	}
	static FString Summary(const FCue& Item)
	{
		switch(Item.Type)
		{
		case EType::Audio: return FString::Printf(TEXT("%.1f s   /   %.0f%%"),Item.Duration,Item.Volume*100);
		case EType::Lighting: return TEXT("Scene GO");
		case EType::Video: return Item.Action;
		default: return FString::Printf(TEXT("Ch %d   %s %d"),Item.Channel,*Item.Action,Item.Data1);
		}
	}

	/** Scrolling time window. Dragging edits only a local ghost until mouse-up. */
	class SLanes final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SLanes){}
			SLATE_ARGUMENT(UTSAVTimeline*, Timeline)
			SLATE_ARGUMENT(TFunction<void(FGuid)>, SelectCue)
		SLATE_END_ARGS()
		void Construct(const FArguments& Args)
		{
			Show=Args._Timeline;
			Select=Args._SelectCue;
			SetClipping(EWidgetClipping::ClipToBounds);
			SetCanTick(true);
			Fit();
		}
		void Fit(){Span=0.; Start=0.; bFollow=true; Invalidate(EInvalidateWidgetReason::Paint);}
		void Zoom(double Factor,double Anchor)
		{
			const double Old=Window();
			const double Ratio=FMath::Clamp((Anchor-Start)/Old,0.,1.);
			Span=FMath::Clamp(Old*Factor,1.,Extent());
			Start=FMath::Clamp(Anchor-Span*Ratio,0.,Extent()-Span);
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		void Choose(FGuid Id,bool bReveal)
		{
			Selection=Id;
			if(Show.IsValid())
			{
				const int32 Index=MotionIndex(Show.Get(),Id);
				if(Index!=INDEX_NONE)
				{
					CastPage=Index/CastPageSize;
					const auto Track=MotionAt(Show.Get(),Index);
					if(bReveal && Track.bRecorded)Reveal(Track.Begin);
				}
				else if(bReveal)
				{
					if(const auto* Item=Show->FindCue(Id)) Reveal(Item->Seconds);
				}
				CastPage=FMath::Clamp(CastPage,0,FMath::Max(0,MotionCount(Show.Get())-1)/CastPageSize);
				CacheTakes();
			}
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		int32 FirstTrack() const {return CastPage*CastPageSize;}
		int32 TrackCount() const
		{
			return Show.IsValid()?FMath::Clamp(MotionCount(Show.Get())-FirstTrack(),0,CastPageSize):0;
		}
		void Browse(int32 Step)
		{
			if(!Show.IsValid() || HasMouseCapture())return;
			const int32 Index=(CastPage+Step)*CastPageSize;
			if(Index>=0 && Index<MotionCount(Show.Get()))Select(MotionAt(Show.Get(),Index).Id);
		}
		void Reveal(double Seconds)
		{
			const double Width=Window();
			if(Seconds<Start || Seconds>=Start+Width)
				Start=FMath::Clamp(Seconds-.18*Width,0.,Extent()-Width);
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		void Follow(){bFollow=true;if(Show.IsValid())Reveal(Show->Position());}
		virtual bool SupportsKeyboardFocus() const override {return true;}
		virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(720,Show.IsValid()&&MotionCount(Show.Get())?268:214);}
		virtual void Tick(const FGeometry& G,double Time,float Delta) override
		{
			SLeafWidget::Tick(G,Time,Delta);
			if(!Show.IsValid())return;
			const double Cursor=Show->Position();
			if(LastPosition!=Cursor || LastRevision!=Show->Revision())
			{
				LastPosition=Cursor;
				if(LastRevision!=Show->Revision())Invalidate(EInvalidateWidgetReason::Layout);
				LastRevision=Show->Revision();
				CacheTakes();
				Start=FMath::Min(Start,Extent()-Window());
				if(Show->Playing() && bFollow && !HasMouseCapture())Reveal(Cursor);
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,
			int32 Layer,const FWidgetStyle&,bool) const override
		{
			if(!Show.IsValid())return Layer;
			const float Width=float(G.GetLocalSize().X), Height=float(G.GetLocalSize().Y);
			if(Width<=Gutter+4 || Height<=Ruler)return Layer;
			const float Row=(Height-Ruler)/float(CueLanes+TrackCount());
			const double Visible=Window(), Scale=(Width-Gutter)/Visible;
			auto Rect=[&G](float X,float Y,float W,float H)
			{
				return G.ToPaintGeometry(FVector2f(W,H),FSlateLayoutTransform(FVector2f(X,Y)));
			};
			auto Box=[&](int32 Z,float X,float Y,float W,float H,FLinearColor Color)
			{
				if(W>0 && H>0) FSlateDrawElement::MakeBox(Out,Layer+Z,Rect(X,Y,W,H),Solid(),ESlateDrawEffect::None,Color);
			};
			auto Text=[&](int32 Z,float X,float Y,const FString& Caption,FLinearColor Color,int32 Points)
			{
				FSlateDrawElement::MakeText(Out,Layer+Z,Rect(X,Y,Width,20),Caption,Font(Points),ESlateDrawEffect::None,Color);
			};
			Box(0,0,0,Width,Height,Ink);
			Text(2,13,7,TEXT("TRACKS"),Muted,9);
			for(int32 I=0;I<CueLanes;++I)
			{
				const float Y=Ruler+I*Row;
				Box(1,0,Y,Width,Row-2,I%2==0?Surface:Pane);
				Box(2,0,Y,3,Row-2,Colors[I]);
				Text(3,13,Y+Row*.5f-9,Titles[I],Colors[I],11);
			}
			for(int32 I=0;I<TrackCount();++I)
			{
				const auto Track=MotionAt(Show.Get(),FirstTrack()+I);
				const float Y=Ruler+(CueLanes+I)*Row;
				const auto Tint=Track.Tint;
				Box(1,0,Y,Width,Row-2,I%2==0?Surface:Pane);
				Box(2,0,Y,3,Row-2,Tint);
				if(Track.Id==Selection)Box(2,3,Y,Gutter-3,Row-2,FMath::Lerp(Surface,Tint,.25f));
				Out.PushClip(FSlateClippingZone(Rect(6,Y,Gutter-12,Row-2)));
				if(Track.bCamera)Text(3,10,Y+Row*.5f-8,TEXT("CAM"),Blue,8);
				Text(3,Track.bCamera?43:13,Y+Row*.5f-9,Track.Name,Track.Id==Selection?White:Tint,10);
				Out.PopClip();
			}
			Out.PushClip(FSlateClippingZone(Rect(Gutter,0,Width-Gutter,Height)));
			double Step=1./Fps(Show.Get());
			for(double Unit : {.1,.25,.5,1.,2.,5.,10.,15.,30.,60.,120.,300.,600.,900.,1800.,3600.,7200.,14400.})
			{
				if(Step*Scale>=106)break;
				Step=Unit;
			}
			for(double At=FMath::CeilToDouble(Start/Step)*Step;At<=Start+Visible;At+=Step)
			{
				const float X=Gutter+float((At-Start)*Scale);
				Box(2,X,0,1,Height,FLinearColor(.16f,.24f,.33f,.55f));
				if(X+78<Width)Text(3,X+6,7,Show->Format(At),Muted,9);
			}
			auto DrawCue=[&](const FCue& Item,bool bSelected)
			{
				const int32 Lane=int32(Item.Type);
				const double At=Dragged==Item.Id?Ghost:Item.Seconds;
				const float Left=Gutter+float((At-Start)*Scale);
				const float Length=Item.Type==EType::Audio ? FMath::Max(6.f,float(Item.Duration*Scale)) : 112.f;
				if(Left>Width || Left+Length<Gutter || (At<Start && Lane!=0))return;
				const float X=FMath::Max(Left,Gutter);
				const float W=FMath::Min(Left+Length,Width)-X;
				const float Y=Ruler+Lane*Row+5;
				const FLinearColor Color=Colors[Lane];
				const int32 Z=bSelected?8:4;
				if(bSelected)Box(Z,X-1,Y-1,W+2,Row-10,White);
				Box(Z+1,X,Y,W,Row-12,bSelected?Color:FMath::Lerp(Surface,Color,.24f));
				Box(Z+2,X,Y,3,Row-12,Color);
				if(Lane==0 && W<90 && X+W+10<Width)
				{
					// Keep the bar to real duration. Short samples still need a readable name.
					Out.PushClip(FSlateClippingZone(Rect(X+W+5,Y,FMath::Min(160.f,Width-X-W-5),Row-12)));
					Text(Z+3,X+W+7,Y+Row*.5f-14,Dragged==Item.Id?Show->Format(At):Item.Name,Mint,10);
					Out.PopClip();
				}
				else if(W>15)
				{
					Out.PushClip(FSlateClippingZone(Rect(X+4,Y,W-6,Row-12)));
					const auto Caption=Dragged==Item.Id?Show->Format(At):Item.Name;
					Text(Z+3,X+8,Y+Row*.5f-14,Caption,bSelected?Ink:White,10);
					Out.PopClip();
				}
			};
			for(const auto& Item:Show->GetCues())if(Item.Id!=Selection)DrawCue(Item,false);
			if(const auto* Item=Show->FindCue(Selection))DrawCue(*Item,true);
			for(int32 I=0;I<TrackCount();++I)
			{
				const auto Track=MotionAt(Show.Get(),FirstTrack()+I);
				const float Y=Ruler+(CueLanes+I)*Row+4;
				if(!Track.bRecorded)
				{
					Text(4,Gutter+8,Y+Row*.5f-13,Track.bCamera?TEXT("Record in the video switcher"):TEXT("Select to record blocking"),Muted,9);
					continue;
				}
				const bool Active=Track.Id==Selection;
				const double At=Dragged==Track.Id?Ghost:Track.Begin;
				const double Offset=At-Track.Begin;
				const auto Tint=Track.Tint;
				const float H=Row-10;
				// A thin line between takes means the last pose is held there.
				const float Begin=FMath::Max(Gutter,Gutter+float((At-Start)*Scale));
				const float End=FMath::Min(Width,Gutter+float((Track.End+Offset-Start)*Scale));
				Box(3,Begin,Y+H*.5f,End-Begin,1,Tint);
				const auto& Intervals=Takes[I];
				for(int32 Segment=0;Segment<Intervals.Num();++Segment)
				{
					const auto& Part=Intervals[Segment];
					const float Left=Gutter+float((Part.Begin+Offset-Start)*Scale);
					if(Left>=Width)break;
					const float Right=Left+FMath::Max(6.f,float((Part.End-Part.Begin)*Scale));
					if(Right<=Gutter)continue;
					const float X=FMath::Max(Left,Gutter), W=FMath::Min(Right,Width)-X;
					if(Active)Box(4,X-1,Y-1,W+2,H+2,White);
					Box(5,X,Y,W,H,Active?Tint:FMath::Lerp(Surface,Tint,.24f));
					Box(6,X,Y,3,H,Tint);
					const bool Outside=W<(Dragged==Track.Id?96:58);
					if(Outside && Intervals.IsValidIndex(Segment+1) && (Intervals[Segment+1].Begin-Part.End)*Scale<106.)continue;
					const FString Caption=Dragged==Track.Id?Show->Format(Part.Begin+Offset):FString::Printf(TEXT("%.1f s"),Part.End-Part.Begin);
					Text(7,Outside?X+W+7:X+8,Y+Row*.5f-13,Caption,Outside?Tint:Active?Ink:White,9);
				}
			}
			const double Pos=bSeek?Ghost:Show->Position();
			const float Needle=Gutter+float((Pos-Start)*Scale);
			if(Needle>=Gutter && Needle<=Width)
			{
				Box(12,Needle-1,0,2,Height,White);
				Box(12,Needle-5,0,10,5,White);
			}
			Out.PopClip();
			return Layer+12;
		}
		virtual FReply OnMouseWheel(const FGeometry& G,const FPointerEvent& E) override
		{
			if(!Show.IsValid() || HasMouseCapture())return FReply::Unhandled();
			if(G.AbsoluteToLocal(E.GetScreenSpacePosition()).X<Gutter && MotionCount(Show.Get())>CastPageSize)
				Browse(E.GetWheelDelta()>0?-1:1);
			else if(E.IsShiftDown())
			{
				bFollow=false;
				Start=FMath::Clamp(Start-E.GetWheelDelta()*.16*Window(),0.,Extent()-Window());
				Invalidate(EInvalidateWidgetReason::Paint);
			}
			else Zoom(E.GetWheelDelta()>0?.65:1./.65,ToSeconds(G,E));
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
		{
			if(!Show.IsValid() || HasMouseCapture() || E.GetEffectingButton()!=EKeys::LeftMouseButton)return FReply::Unhandled();
			const FVector2D P=G.AbsoluteToLocal(E.GetScreenSpacePosition());
			const int32 Lane=FMath::FloorToInt((P.Y-Ruler)*(CueLanes+TrackCount())/FMath::Max(1.,double(G.GetLocalSize().Y)-Ruler));
			const double Point=ToSeconds(G,E), Scale=(G.GetLocalSize().X-Gutter)/Window();
			if(Lane>=CueLanes && Lane<CueLanes+TrackCount())
			{
				const auto Track=MotionAt(Show.Get(),FirstTrack()+Lane-CueLanes);
				Select(Track.Id);
				if(P.X<Gutter || Show->Playing() || Show->Chase() || !Track.bRecorded)return FReply::Handled();
				Ghost=Track.Begin;
				Grab=Point-Ghost;
				if(Grab<0 || Grab*Scale>FMath::Max(6.,(Track.End-Ghost)*Scale))return FReply::Handled();
				Dragged=Track.Id;
				OriginX=P.X;
				bMoved=false;
				return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this),EFocusCause::Mouse);
			}
			if(P.X<Gutter)return FReply::Unhandled();
			auto Hit=[&](const FCue& Item){
				if(int32(Item.Type)!=Lane || Point<Item.Seconds || (Lane!=0 && Item.Seconds<Start))return false;
				return (Point-Item.Seconds)*Scale < (Lane==0 ? FMath::Max(6.,Item.Duration*Scale):112.);
			};
			const auto& All=Show->GetCues();
			const FCue* Pick=Show->FindCue(Selection);
			if(!Pick || !Hit(*Pick))
			{
				Pick=nullptr;
				for(int32 I=All.Num()-1;I>=0;--I)if(Hit(All[I])){Pick=&All[I];break;}
			}
			if(Pick)
			{
				Dragged=Pick->Id;
				Ghost=Pick->Seconds;
				Grab=Point-Pick->Seconds;
				Select(Dragged);
				if(Show->Playing()){Dragged.Invalidate();return FReply::Handled();}
			}
			else
			{
				if(Show->Chase() || Show->RecordingCamera())return FReply::Handled();
				bSeek=true;
				Ghost=Snap(Point);
			}
			OriginX=P.X;
			bMoved=false;
			Invalidate(EInvalidateWidgetReason::Paint);
			return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this),EFocusCause::Mouse);
		}
		virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
		{
			if(!HasMouseCapture() || !Show.IsValid())return FReply::Unhandled();
			bMoved|=FMath::Abs(G.AbsoluteToLocal(E.GetScreenSpacePosition()).X-OriginX)>2.;
			if(bMoved || bSeek)Ghost=Snap(ToSeconds(G,E)-(bSeek?0.:Grab));
			Invalidate(EInvalidateWidgetReason::Paint);
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& E) override
		{
			if(E.GetEffectingButton()!=EKeys::LeftMouseButton || !HasMouseCapture())return FReply::Unhandled();
			if(Show.IsValid())
			{
				if(bSeek && !Show->Chase() && !Show->RecordingCamera()){Show->Seek(Snap(ToSeconds(G,E)));bFollow=true;}
				else if(bMoved && !Show->Playing() && !Show->Chase())
				{
					if(const auto* Current=Show->FindCue(Dragged))
					{
						FCue Moved=*Current;
						Moved.Seconds=Snap(ToSeconds(G,E)-Grab);
						Show->SaveCue(Moved);
					}
					else if(Performer(Show.Get(),Dragged))Show->ShiftMovement(Dragged,Snap(ToSeconds(G,E)-Grab));
					else if(CameraTrack(Show.Get(),Dragged))Show->ShiftCameraMoves(Dragged,Snap(ToSeconds(G,E)-Grab));
				}
			}
			return FReply::Handled().ReleaseMouseCapture();
		}
		virtual void OnMouseCaptureLost(const FCaptureLostEvent& E) override
		{
			Dragged.Invalidate();
			bSeek=false;
			Invalidate(EInvalidateWidgetReason::Paint);
			SLeafWidget::OnMouseCaptureLost(E);
		}
	private:
		static constexpr float Gutter=152.f,Ruler=30.f;
		int32 CastPage=0;
		struct FTake {double Begin,End;};
		TArray<FTake> Takes[CastPageSize];
		int32 CachedPage=INDEX_NONE,CachedRevision=INDEX_NONE;
		void CacheTakes()
		{
			// Only visit samples when the row changes, never on the playback paint path.
			if(CachedPage==CastPage && CachedRevision==Show->Revision())return;
			CachedPage=CastPage;
			CachedRevision=Show->Revision();
			for(int32 I=0;I<TrackCount();++I)
			{
				auto& Intervals=Takes[I];
				Intervals.Reset();
				const auto Collect=[&Intervals](const auto& Track){
					for(const auto& Sample:Track.Keys)
					{
						if(Sample.bCut || Intervals.IsEmpty())Intervals.Add(FTake{Sample.Seconds,Sample.Seconds});
						else Intervals.Last().End=Sample.Seconds;
					}
				};
				const int32 Index=FirstTrack()+I;
				const auto& Data=Show->GetData();
				if(Data.Performers.IsValidIndex(Index))Collect(Data.Performers[Index]);
				else Collect(Data.CameraTracks[Index-Data.Performers.Num()]);
			}
		}
		TWeakObjectPtr<UTSAVTimeline> Show;
		TFunction<void(FGuid)> Select;
		FGuid Selection,Dragged;
		bool bSeek=false,bMoved=false,bFollow=true;
		double Start=0,Span=0,OriginX=0,Ghost=0,Grab=0,LastPosition=-1;
		int32 LastRevision=-1;
		double Extent() const {return Show.IsValid()?FMath::Min(86400.,FMath::Max(Show->Length(),Show->Position()+1.)):60.;}
		double Window() const {return Span>0?FMath::Min(Span,Extent()):Extent();}
		double Snap(double Seconds) const
		{
			const double Rate=Fps(Show.Get());
			return FMath::Max(0.,FMath::RoundToDouble(Seconds*Rate)/Rate);
		}
		double ToSeconds(const FGeometry& G,const FPointerEvent& E) const
		{
			const double Pixel=G.AbsoluteToLocal(E.GetScreenSpacePosition()).X-Gutter;
			return Start+FMath::Clamp(Pixel/FMath::Max(1.,double(G.GetLocalSize().X)-Gutter),0.,1.)*Window();
		}
	};

	class SPanel final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPanel) {}
			SLATE_ARGUMENT(UTSAVTimeline*, Timeline)
			SLATE_ARGUMENT(UTSAVTimelineWidget*, Owner)
		SLATE_END_ARGS()
		void Construct(const FArguments& Args)
		{
			Show=Args._Timeline;
			Host=Args._Owner;
			if(!Show.IsValid())return;
			if(MotionCount(Show.Get()))
			{
				bCast=true;
				Selected=Performer(Show.Get(),Show->LastPerformer())?Show->LastPerformer():MotionAt(Show.Get(),0).Id;
			}
			// A detached desk stays open during rehearsal, but only the 3D viewport
			// may change the transport until control returns to this page.
			auto Layout=SNew(SVerticalBox).IsEnabled_Lambda([this]{return Show.IsValid()&&!Show->ControlledId().IsValid();});
			Layout->AddSlot().AutoHeight().Padding(0,0,0,12)[Transport()];
			Layout->AddSlot().AutoHeight().Padding(0,0,0,9)[Tools()];
			Layout->AddSlot().AutoHeight()[SAssignNew(Lanes,SLanes).Timeline(Show.Get())
				.SelectCue([this](FGuid Id){Choose(Id,false);})];
			Layout->AddSlot().AutoHeight().Padding(0,8,0,12)
				[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("Click the ruler to seek. Drag to retime. Scroll to zoom, Shift + scroll to pan."),Muted,10,false)]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,16,0)[CastPages()]
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted)
					.Text_Lambda([this]{return Show.IsValid()?Txt(TEXT("End   ")+Show->Format(Show->Length())):FText::GetEmpty();})]];
			Layout->AddSlot().FillHeight(1)[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(.48f).Padding(0,0,6,0)
				[Card(SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(.45f)[ListTab(false)]
						+SHorizontalBox::Slot().FillWidth(.55f).Padding(6,0,0,0)[ListTab(true)]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[SNew(SBox).Padding(FMargin(6,0,0,0)).Visibility_Lambda([this]{return !bCast&&Show.IsValid()&&Show->GetCues().Num()>PageSize?EVisibility::Visible:EVisibility::Collapsed;})
								[SNew(SHorizontalBox)
									+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("<"),[this]{Page(-1);},Key,TEXT("Previous cue page"))]
									+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8,0)
									[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted).Text_Lambda([this]{
										return Txt(FString::Printf(TEXT("%d / %d"),PageIndex+1,Show.IsValid()?FMath::DivideAndRoundUp(Show->GetCues().Num(),PageSize):1));})]
									+SHorizontalBox::Slot().AutoWidth()[Button(TEXT(">"),[this]{Page(1);},Key,TEXT("Next cue page"))]]]]
					+SVerticalBox::Slot().FillHeight(1)[SAssignNew(Rows,SScrollBox)])]
				+SHorizontalBox::Slot().FillWidth(.52f).Padding(6,0,0,0)
				[Card(SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1)[Tab(TEXT("Cue details"),false)]
						+SHorizontalBox::Slot().FillWidth(1).Padding(6,0,0,0)[Tab(TEXT("MIDI setup"),true)]]
					+SVerticalBox::Slot().FillHeight(1)[SAssignNew(Inspector,SScrollBox)])]];
			Layout->AddSlot().AutoHeight().Padding(0,11,0,0)
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,10,0)[StatusLine()]
					+SHorizontalBox::Slot().AutoWidth()[PortLamp(true)]
					+SHorizontalBox::Slot().AutoWidth().Padding(14,0,0,0)[PortLamp(false)]];
			ChildSlot[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Ink).Padding(0)
				[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
					[SNew(SBox).WidthOverride(1080).HeightOverride(714)
						[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Ink).Padding(16)[Layout]]]]];
			Refresh();
		}

		virtual void Tick(const FGeometry& G,double Time,float Delta) override
		{
			SCompoundWidget::Tick(G,Time,Delta);
			if(Show.IsValid() && (Show->Revision()!=Revision || bDirty))Refresh();
		}
	private:
		TWeakObjectPtr<UTSAVTimeline> Show;
		TWeakObjectPtr<UTSAVTimelineWidget> Host;
		TSharedPtr<SLanes> Lanes;
		TSharedPtr<SScrollBox> Rows,Inspector;
		FGuid Selected;
		bool bMidi=false,bDirty=true,bCast=false;
		FGuid LastCue,LastTrack;
		enum class EPrompt : uint8 {None,Clear,Delete,Preview};
		EPrompt Prompt=EPrompt::None;
		int32 RemoveIndex=INDEX_NONE;
		int32 Revision=-1;
		static constexpr int32 PageSize=128;
		int32 PageIndex=0;
		FString Warning;
		double WarningUntil=0;

		TSharedRef<SWidget> Label(const FString& Title,FLinearColor Color=White,int32 Points=10,bool Bold=true)
		{
			return SNew(STextBlock).Text(Txt(Title)).ColorAndOpacity(Color).Font(Font(Points,Bold))
				.ToolTipText(Txt(Title)).OverflowPolicy(ETextOverflowPolicy::Ellipsis);
		}
		TSharedRef<SWidget> Hint(const FString& Message)
		{
			return SNew(STextBlock).Text(Txt(Message)).Font(Font(10,false)).ColorAndOpacity(Muted).AutoWrapText(true);
		}
		TSharedRef<SWidget> Card(TSharedRef<SWidget> Body)
		{
			return SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Surface).Padding(12)[Body];
		}
		TSharedRef<SButton> Button(const FString& Title,TFunction<void()> Fn,FLinearColor Tint=Key,const FString& Tip=FString())
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Tint)
				.ContentPadding(FMargin(12,8)).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ToolTipText(Txt(Tip.IsEmpty()?Title:Tip))
				.OnClicked_Lambda([this,Fn=MoveTemp(Fn)]{if(Show.IsValid())Fn();return FReply::Handled();})
				[Label(Title,Tint==Mint?Ink:White,10)];
		}
		TSharedRef<SWidget> Tab(const FString& Title,bool Midi)
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,7)).HAlign(HAlign_Center)
				.ButtonColorAndOpacity_Lambda([this,Midi]{return FSlateColor(bMidi==Midi?TSAVDialog::Action:Pane);})
				.OnClicked_Lambda([this,Midi]{bMidi=Midi; Prompt=EPrompt::None; bDirty=true; Inspector->ScrollToStart(); return FReply::Handled();})
				[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(White)
					.Text_Lambda([this,Midi,Title]{
						if(Midi || !bCast)return Txt(Title);
						return Txt(Show.IsValid()&&CameraTrack(Show.Get(),Selected)?TEXT("Camera moves"):TEXT("Blocking"));
					})];
		}
		TSharedRef<SWidget> ListTab(bool Cast)
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(8,7)).HAlign(HAlign_Center)
				.ButtonColorAndOpacity_Lambda([this,Cast]{return FSlateColor(bCast==Cast?TSAVDialog::Action:Pane);})
				.OnClicked_Lambda([this,Cast]{
					if(!Show.IsValid())return FReply::Handled();
					FocusList(Cast);
					return FReply::Handled();
				})
				[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(White).Text_Lambda([this,Cast]{
					const int32 Count=Show.IsValid()?(Cast?MotionCount(Show.Get()):Show->GetCues().Num()):0;
					const bool Cameras=Show.IsValid()&&!Show->GetData().CameraTracks.IsEmpty();
					const TCHAR* Title=Cast?(Cameras?TEXT("Characters + cameras"):TEXT("Characters")):TEXT("Cue list");
					return Txt(FString::Printf(TEXT("%s   /   %d"),Title,Count));
				})];
		}
		TSharedRef<SWidget> CastPages()
		{
			auto Arrow=[this](int32 Step){
				return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Key).ContentPadding(FMargin(8,2))
					.ToolTipText(Txt(Step<0?TEXT("Previous movement tracks"):TEXT("Next movement tracks")))
					.IsEnabled_Lambda([this,Step]{
						const int32 Index=Lanes->FirstTrack()+Step*CastPageSize;
						return Show.IsValid() && Index>=0 && Index<MotionCount(Show.Get());
					})
					.OnClicked_Lambda([this,Step]{Lanes->Browse(Step);return FReply::Handled();})[Label(Step<0?TEXT("<"):TEXT(">"),White,9)];
			};
			return SNew(SHorizontalBox).Visibility_Lambda([this]{return Show.IsValid()&&MotionCount(Show.Get())>CastPageSize?EVisibility::Visible:EVisibility::Collapsed;})
				+SHorizontalBox::Slot().AutoWidth()[Arrow(-1)]
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8,0)
				[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(Muted).Text_Lambda([this]{
					if(!Show.IsValid())return FText::GetEmpty();
					return Txt(FString::Printf(TEXT("Tracks  %d-%d of %d"),Lanes->FirstTrack()+1,Lanes->FirstTrack()+Lanes->TrackCount(),MotionCount(Show.Get())));
				})]
				+SHorizontalBox::Slot().AutoWidth()[Arrow(1)];
		}
		void Warn(const FString& Value)
		{
			Warning=Value;
			WarningUntil=FPlatformTime::Seconds()+6;
			bDirty=true;
		}
		TSharedRef<SWidget> StatusLine()
		{
			auto Status=[this]{
				if(!Show.IsValid())return Txt(TEXT("Reopen Timeline in the current event."));
				if(FPlatformTime::Seconds()<WarningUntil)return Txt(Warning);
				const FString Message=Show->Status();
				return Txt(!Message.IsEmpty()?Message:Show->Playing()?TEXT("Playing. Pause to edit. Playback continues when you switch tabs."):
					TEXT("Add cues at the playhead. Save the event to keep your timeline."));
			};
			return SNew(STextBlock).Font(Font(10,false)).ColorAndOpacity(Amber).Text_Lambda(Status)
				.ToolTipText_Lambda(Status).OverflowPolicy(ETextOverflowPolicy::Ellipsis);
		}
		TSharedRef<SWidget> PortLamp(bool Input)
		{
			return SNew(STextBlock).Font(Font(10))
				.ColorAndOpacity_Lambda([this,Input]{return Show.IsValid()&&Show->Armed(Input)?Mint:Muted;})
				.Text_Lambda([this,Input]{return Txt(FString(Input?TEXT("MIDI IN   "):TEXT("MIDI OUT   "))+
					(Show.IsValid()&&Show->Armed(Input)?TEXT("ON"):TEXT("OFF")));});
		}
		TSharedRef<SWidget> Combo(TFunction<FString()> Caption,TFunction<TSharedRef<SWidget>()> Factory,FLinearColor Tint=White)
		{
			auto Title=[this,Caption=MoveTemp(Caption)]{return Show.IsValid()?Txt(Caption()):FText::GetEmpty();};
			return SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Key)
				.ContentPadding(FMargin(10,7)).HAlign(HAlign_Fill)
				.OnGetMenuContent_Lambda([this,Factory=MoveTemp(Factory)]{return Show.IsValid()?Factory():Label(TEXT("Unavailable"));})
				.ButtonContent()[SNew(STextBlock).Text_Lambda(Title).Font(Font(10)).ToolTipText_Lambda(Title)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ColorAndOpacity(Tint)];
		}
		void Option(TSharedRef<SScrollBox> Menu,const FString& Title,TFunction<void()> Action)
		{
			auto Choice=Button(Title,[Action=MoveTemp(Action)]{FSlateApplication::Get().DismissAllMenus(); Action();});
			Choice->SetHAlign(HAlign_Left);
			Menu->AddSlot().Padding(0,0,0,3)[Choice];
		}
		TSharedRef<SWidget> Popup(TSharedRef<SScrollBox> Menu,float Width=294)
		{
			return SNew(SBox).WidthOverride(Width).MaxDesiredHeight(310)[Menu];
		}
		TSharedRef<SWidget> Transport()
		{
			auto Manual=[this]{return Show.IsValid()&&!Show->Chase();};
			auto CanSeek=[this,Manual]{return Manual()&&!Show->RecordingCamera();};
			auto PlayKey=Button(TEXT("Play / Go"),[this]{Lanes->Follow(); Show->Play();},Mint,TEXT("Play or release a manual hold. Fixed cues keep their original show time."));
			PlayKey->SetEnabled(TAttribute<bool>::CreateLambda([this,Manual]{return Manual()&&(!Show->Playing()||Show->Holding());}));
			auto PauseKey=Button(TEXT("Pause"),[this]{Show->Pause();});
			PauseKey->SetEnabled(TAttribute<bool>::CreateLambda([this,Manual]{return Manual()&&Show->Playing();}));
			auto NextKey=Button(TEXT("Next cue"),[this]{Show->Next();Lanes->Follow();});
			NextKey->SetEnabled(TAttribute<bool>::CreateLambda(CanSeek));
			return SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,15,0)[Label(TEXT("Timeline"),White,18)]
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,18,0)
					[SNew(STextBlock).Font(Font(21)).ColorAndOpacity(Mint)
						.Text_Lambda([this]{return Show.IsValid()?Txt(Show->Format(Show->Position())):FText::GetEmpty();})]
				+SHorizontalBox::Slot().AutoWidth()[PlayKey]
				+SHorizontalBox::Slot().AutoWidth().Padding(5,0)[PauseKey]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Stop"),[this]{Show->Stop();Lanes->Follow();},TSAVDialog::Danger)]
				+SHorizontalBox::Slot().AutoWidth().Padding(5,0)[NextKey]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Sync report"),[this]{Show->ExportSyncReport();},Key,
					TEXT("Pause or stop to export the latest run. A new playback location starts a fresh report."))]
				+SHorizontalBox::Slot().AutoWidth().Padding(10,0,5,0)
					[SNew(SBox).WidthOverride(140).IsEnabled_Lambda(CanSeek)
						[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(9,8)).HintText(Txt(TEXT("Go to time…")))
							.ToolTipText(Txt(TEXT("Type HH:MM:SS:FF or seconds and press Enter. Use +=5 to advance five seconds.")))
							.SelectAllTextWhenFocused(true).ClearKeyboardFocusOnCommit(true)
							.OnTextCommitted_Lambda([this](const FText& Text,ETextCommit::Type How){
								if(How!=ETextCommit::OnEnter || !Show.IsValid() || Show->Chase())return;
								double At=0;
								if(TimeValue(Text.ToString(),Show->Position(),At)){Show->Seek(At);Lanes->Follow();}
							})]]
				+SHorizontalBox::Slot().AutoWidth()
					[SNew(SBox).WidthOverride(108).IsEnabled_Lambda([this]{return Editable()&&!Show->Chase();})
						[Combo([this]{return RateName(Show->Rate());},[this]{
							auto Menu=SNew(SScrollBox);
							for(int32 Rate:{24,25,2997,30,60})Option(Menu,RateName(Rate),[this,Rate]{Show->SetRate(Rate);});
							return Popup(Menu,130);
						})]]
				+SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Center).VAlign(VAlign_Center)
					[SNew(STextBlock).ColorAndOpacity_Lambda([this]{
						return FSlateColor(Show.IsValid()&&Show->RecordingCamera()?Amber:Mint);
					}).Font(Font(10)).Text_Lambda([this]{
						if(Show.IsValid()&&Show->RecordingCamera())return Txt(TEXT("REC CAM"));
						return Txt(Show.IsValid()&&Show->Chase()?TEXT("MTC"):Show.IsValid()&&Show->Holding()?TEXT("HOLD"):Show.IsValid()&&Show->Playing()?TEXT("PLAYING"):TEXT("READY"));
					})]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Close"),[this]{if(Host.IsValid())Host->RemoveFromParent();},Key,
					TEXT("Close the timeline. Playback and armed MIDI ports stay active."))];
		}
		bool Editable() const {return Show.IsValid()&&!Show->Playing()&&!Show->Chase()&&!Show->ControlledId().IsValid()&&!Show->RecordingCamera();}
		TSharedRef<SWidget> Tools()
		{
			return SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).IsEnabled_Lambda([this]{return Editable();})
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("+ Audio file"),[this]{Audio(FCue());},TSAVDialog::Action,
							TEXT("Choose a local media file and start its audio at the playhead."))]
						+SHorizontalBox::Slot().AutoWidth().Padding(6,0)
							[Combo([]{return FString(TEXT("+ Light scene"));},[this]{return Targets(false);},Amber)]
						+SHorizontalBox::Slot().AutoWidth()
							[Combo([]{return FString(TEXT("+ Video"));},[this]{return Targets(true);},Blue)]
						+SHorizontalBox::Slot().AutoWidth().Padding(6,0)
							[Combo([]{return FString(TEXT("+ MIDI"));},[this]{return MidiActions();},Lilac)]
						+SHorizontalBox::Slot().AutoWidth()
							[Button(TEXT("+ Character"),[this]{NewCharacter();},TSAVDialog::Action,TEXT("Add a character with a new blocking track."))]]]
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(8,0)
					[SNew(STextBlock).Font(Font(10,false)).ColorAndOpacity(Muted)
						.Text_Lambda([this]{return Txt(Editable()?TEXT("Add at playhead"):TEXT("Pause to edit"));})]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("−"),[this]{Lanes->Zoom(2.,Show->Position());},Key,TEXT("Zoom out"))]
				+SHorizontalBox::Slot().AutoWidth().Padding(4,0)[Button(TEXT("+"),[this]{Lanes->Zoom(.5,Show->Position());},Key,TEXT("Zoom in"))]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Fit"),[this]{Lanes->Fit();},Key,TEXT("Show the full timeline"))]
				+SHorizontalBox::Slot().AutoWidth().Padding(5,0,0,0)[Button(TEXT("Follow"),[this]{Lanes->Follow();},Key,TEXT("Keep playhead in view"))];
		}

		void NewCharacter()
		{
			if(!Editable())return;
			WarningUntil=0;
			const FGuid Id=Show->AddPerformer();
			if(Id.IsValid())Choose(Id,false);
		}
		void FocusList(bool Cast)
		{
			const auto& Cues=Show->GetCues();
			bCast=Cast;
			const FGuid Track=MotionIndex(Show.Get(),LastTrack)!=INDEX_NONE?LastTrack:MotionCount(Show.Get())?MotionAt(Show.Get(),0).Id:FGuid();
			const FGuid Cue=Show->FindCue(LastCue)?LastCue:Cues.IsEmpty()?FGuid():Cues[0].Id;
			Choose(Cast?Track:Cue,false);
		}
		void Choose(FGuid Id,bool bReveal=true)
		{
			Prompt=EPrompt::None;
			bMidi=false;
			bDirty=true;
			WarningUntil=0;
			if(Id.IsValid())bCast=MotionIndex(Show.Get(),Id)!=INDEX_NONE;
			Selected=Id;RemoveIndex=INDEX_NONE;
			(bCast?LastTrack:LastCue)=Id;
			Lanes->Choose(Id,bReveal);
			Inspector->ScrollToStart();
		}
		void Save(FCue Item)
		{
			if(!Editable())return;
			WarningUntil=0;
			if(Show->SaveCue(Item))Choose(Item.Id);
			else bDirty=true;
		}
		void Audio(FCue Item)
		{
			if(!Show->FindCue(Item.Id))Item.Seconds=Show->Position();
			Item.Type=EType::Audio;
			if(Show->ImportAudio(Item))Save(Item);
		}
		bool TimeValue(const FString& Value,double Base,double& At)
		{
			if((TSAVCalc::Evaluate(Value,Base,At)||Show->Parse(Value,At)) && At>=0 && At<86400)return true;
			Warn(TEXT("Use HH:MM:SS:FF or a nonnegative time in seconds."));
			return false;
		}
		TSharedRef<SWidget> Targets(bool Video,FGuid Existing={})
		{
			auto Menu=SNew(SScrollBox);
			auto Choices=Video?Show->VideoChoices():Show->LightingChoices();
			auto Add=[this,Menu,Existing](FCue Item)
			{
				const FString Title=Item.Name;
				Option(Menu,Title,[this,Existing,Item]()mutable{
					if(const auto* Old=Show->FindCue(Existing))
					{
						Item.Id=Old->Id;
						Item.Seconds=Old->Seconds;
						if(Item.InputId.IsValid() && Old->InputId.IsValid())Item.Action=Old->Action;
					}
					else Item.Seconds=Show->Position();
					Save(Item);
				});
			};
			TSet<FGuid> Routers;
			for(auto& Item:Choices)
			{
				Item.Type=Video?EType::Video:EType::Lighting;
				if(!Video){Add(Item);continue;}
				if(!Routers.Contains(Item.SwitcherId))
				{
					Routers.Add(Item.SwitcherId);
					FString Router,Input;
					if(!Item.Name.Split(TEXT(" / "),&Router,&Input))Router=Item.Name;
					for(const FString& Action:{FString(TEXT("Cut")),FString(TEXT("Auto"))})
					{
						auto Take=Item; Take.InputId.Invalidate(); Take.Action=Action; Take.Name=Router+TEXT(" / ")+Action;
						Add(Take);
					}
				}
				if(Item.InputId.IsValid()){Item.Action=TEXT("Program");Add(Item);}
			}
			if(Choices.IsEmpty())Menu->AddSlot()[Hint(Video?TEXT("Add a switcher in the Video menu, then choose an input here."):
				TEXT("Capture a scene in the Light show first."))];
			return Popup(Menu,380);
		}
		TSharedRef<SWidget> MidiActions(FGuid Existing={})
		{
			auto Menu=SNew(SScrollBox);
			for(const TCHAR* Value:{TEXT("Note"),TEXT("CC"),TEXT("Program")})
			{
				const FString Action=Value;
				Option(Menu,MidiAction(Action),[this,Action,Existing]{
					FCue Item;
					Item.Type=EType::Midi;
					Item.Seconds=Show->Position();
					Item.Name=TEXT("MIDI ")+MidiAction(Action);
					if(const auto* Old=Show->FindCue(Existing))
					{
						Item=*Old;
						if(Item.Name==TEXT("MIDI ")+MidiAction(Item.Action))Item.Name=TEXT("MIDI ")+MidiAction(Action);
					}
					if(Action==TEXT("Note") && !Item.Data2)Item.Data2=127;
					Item.Action=Action;
					Save(Item);
				});
			}
			return Popup(Menu,208);
		}
		void Page(int32 Step)
		{
			const int32 Offset=(PageIndex+Step)*PageSize;
			if(Show->GetCues().IsValidIndex(Offset))Choose(Show->GetCues()[Offset].Id);
		}
		void Refresh()
		{
			bDirty=false;
			if(Revision!=Show->Revision()){Prompt=EPrompt::None;RemoveIndex=INDEX_NONE;}
			Revision=Show->Revision();
			if(bCast)
			{
				if(MotionIndex(Show.Get(),Selected)==INDEX_NONE)
					Selected=MotionCount(Show.Get())?MotionAt(Show.Get(),0).Id:FGuid();
				LastTrack=Selected;
			}
			else
			{
				if(!Show->FindCue(Selected))Selected=Show->GetCues().IsEmpty()?FGuid():Show->GetCues()[0].Id;
				LastCue=Selected;
			}
			Lanes->Choose(Selected,false);
			Rows->ClearChildren();
			Inspector->ClearChildren();
			if(bCast)
			{
				CastRows();
				if(bMidi)MidiSetup();
				else if(const auto* Track=Performer(Show.Get(),Selected))Blocking(*Track);
				else if(const auto* Camera=CameraTrack(Show.Get(),Selected))CameraMoves(*Camera);
				else
				{
					Inspector->AddSlot().Padding(0,18,0,8)[Label(TEXT("Rehearse one person at a time"),White,12)];
					Inspector->AddSlot()[Hint(TEXT("Add a character, name their row, then enter Blocking. Record a walk with WASD and the mouse or a controller. On playback every character follows their own row."))];
				}
				return;
			}
			if(Show->GetCues().IsEmpty())
			{
				Rows->AddSlot().Padding(0,30,0,8).HAlign(HAlign_Center)[Label(TEXT("Build a show from the playhead"),White,13)];
				Rows->AddSlot().Padding(34,0)[Hint(TEXT("Add a sound file, lighting scene, switcher or MIDI cue. Choose + Character to record a walk in Blocking."))];
			}
			const auto& Cues=Show->GetCues();
			PageIndex=FMath::Max(0,Cues.IndexOfByPredicate([this](const FCue& Item){return Item.Id==Selected;}))/PageSize;
			for(int32 I=PageIndex*PageSize;I<FMath::Min(Cues.Num(),(PageIndex+1)*PageSize);++I)
			{
				const auto& Item=Cues[I];
				const auto Id=Item.Id;
				const int32 Lane=int32(Item.Type);
				auto Row=SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,9))
					.ButtonColorAndOpacity(Selected==Id?TSAVDialog::Action:Pane)
					.OnClicked_Lambda([this,Id]{Choose(Id);return FReply::Handled();})
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(93)[Label(Show->Format(Item.Seconds))]]
						+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(72)[Label(Titles[Lane],Colors[Lane])]]
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Label((Item.bHoldBefore?FString(TEXT("[HOLD] ")):Item.bFixedTime?FString(TEXT("[FIXED] ")):FString())+Item.Name)]
						+SHorizontalBox::Slot().AutoWidth()[Label(Summary(Item),Muted,9,false)]];
				Rows->AddSlot().Padding(0,0,0,4)[Row];
				if(Selected==Id)Rows->ScrollDescendantIntoView(Row,false);
			}
			if(bMidi)MidiSetup();
			else if(const auto* Item=Show->FindCue(Selected))Details(*Item);
			else
			{
				Inspector->AddSlot().Padding(0,24,0,8)[Label(TEXT("Control playback from a MIDI device"),Lilac,12)];
				Inspector->AddSlot()[Hint(TEXT("Open MIDI setup to choose ports and learn transport controls, or follow incoming MIDI timecode. Use a virtual MIDI port to connect another application on this PC."))];
			}
		}
		TSharedRef<SWidget> Field(const FString& Title,TSharedRef<SWidget> Body)
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[Label(Title,Muted,9)]
				+SVerticalBox::Slot().AutoHeight()[Body];
		}
		TSharedRef<SWidget> Edit(const FString& Caption,const FString& Value,TFunction<void(FCue&,const FString&)> Apply)
		{
			return Field(Caption,SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(9,6)).Text(Txt(Value))
				.ClearKeyboardFocusOnCommit(true).SelectAllTextWhenFocused(true).RevertTextOnEscape(true)
				.OnTextCommitted_Lambda([this,Id=Selected,Apply=MoveTemp(Apply),Value](const FText& NewText,ETextCommit::Type How){
					if(!Editable() || How==ETextCommit::OnCleared || Value==NewText.ToString())return;
					if(const auto* Current=Show->FindCue(Id))
					{
						FCue Updated=*Current;
						WarningUntil=0;
						Apply(Updated,NewText.ToString().TrimStartAndEnd());
						if(WarningUntil==0){Show->SaveCue(Updated);bDirty=true;}
					}
				}));
		}
		template<class T>
		TSharedRef<SWidget> Numeric(const FCue& Item,const FString& Caption,T FCue::*Member)
		{
			return Edit(Caption,Number(Item.*Member),[this,Member](FCue& Cue,const FString& Value){
				if(!TSAVCalc::Evaluate(Value,Cue.*Member,Cue.*Member))Warn(TEXT("Enter a valid number or calculation."));
			});
		}
		TSharedRef<SWidget> Pair(TSharedRef<SWidget> Left,TSharedRef<SWidget> Right,float Ratio=.5f)
		{
			return SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(Ratio).Padding(0,0,8,0)[Left]
				+SHorizontalBox::Slot().FillWidth(1.f-Ratio)[Right];
		}
		void CastRows()
		{
			const auto& Data=Show->GetData();
			if(!MotionCount(Show.Get()))
			{
				Rows->AddSlot().Padding(0,12,0,10).HAlign(HAlign_Center)[Label(TEXT("No movement tracks yet"),Muted,12)];
				auto Add=Button(TEXT("+ Character"),[this]{NewCharacter();},TSAVDialog::Action);
				Add->SetEnabled(TAttribute<bool>::CreateLambda([this]{return Editable();}));
				Rows->AddSlot().HAlign(HAlign_Center)[Add];
				Rows->AddSlot().Padding(0,10,0,0)[Hint(TEXT("Record camera moves in the video switcher to add a camera track here."))];
				return;
			}
			const auto AddRow=[this](const auto& Track,FLinearColor Color,bool bCamera){
				const FGuid Id=Track.Id;
				auto Row=SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,10))
					.ButtonColorAndOpacity(Selected==Id?TSAVDialog::Action:Pane)
					.OnClicked_Lambda([this,Id]{Choose(Id);return FReply::Handled();})
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,10,0)
						[SNew(SBox).WidthOverride(6)[SNew(SBorder).BorderImage(Solid()).Padding(0).BorderBackgroundColor(Color)]]
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Label(bCamera?TEXT("Camera   /   ")+Track.Name:Track.Name)]
						+SHorizontalBox::Slot().AutoWidth()[Label(Track.Keys.IsEmpty()?FString(TEXT("Ready to record")):Show->Format(Track.Keys[0].Seconds),Muted,10,false)]
						+SHorizontalBox::Slot().AutoWidth().HAlign(HAlign_Right)
						[SNew(SBox).WidthOverride(82).HAlign(HAlign_Right)[Label(TakeLength(Track),Color,10)]]];
				Rows->AddSlot().Padding(0,0,0,4)[Row];
				if(Selected==Id)Rows->ScrollDescendantIntoView(Row,false);
			};
			for(const auto& Track:Data.Performers)AddRow(Track,ATSAVPerformer::TrackColor(Track.ColorIndex),false);
			for(const auto& Track:Data.CameraTracks)AddRow(Track,Blue,true);
			Rows->AddSlot().Padding(0,6,10,0)[Hint(TEXT("Select a track here or on the timeline. Drag a take to shift the whole row."))];
		}
		TSharedRef<SWidget> TrackEdit(const FString& Caption,const FString& Value,TFunction<void(const FString&)> Commit)
		{
			return Field(Caption,SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(9,6)).Text(Txt(Value))
				.ClearKeyboardFocusOnCommit(true).SelectAllTextWhenFocused(true).RevertTextOnEscape(true)
				.OnTextCommitted_Lambda([this,Commit=MoveTemp(Commit),Value](const FText& Next,ETextCommit::Type How){
					if(!Editable() || How==ETextCommit::OnCleared || Next.ToString()==Value)return;
					WarningUntil=0;
					Commit(Next.ToString().TrimStartAndEnd());
					bDirty=true;
				}));
		}
		void BeginBlocking(FGuid Id)
		{
			if(!Host.IsValid() || !Editable())return;
			WarningUntil=0;
			auto* Player=Cast<ATSAVPlayerController>(Host->GetOwningPlayer());
			if(!Player){Warn(TEXT("Open this event in the 3D viewer to begin."));return;}
			if(!Player->BeginBlocking(Id))
			{
				Warn(TEXT("Finish the current viewer action and pause playback before entering Blocking."));
				return;
			}
			if(Host.IsValid() && Host->IsInViewport())Host->RemoveFromParent();
		}
		void Preview(FGuid Id)
		{
			if(!Editable())return;
			const int32 Index=MotionIndex(Show.Get(),Id);
			if(Index==INDEX_NONE)return;
			const auto Track=MotionAt(Show.Get(),Index);
			if(!Track.bRecorded)return;
			if(Show->Armed(false) && Prompt!=EPrompt::Preview){Prompt=EPrompt::Preview;bDirty=true;return;}
			Prompt=EPrompt::None;
			WarningUntil=0;
			bDirty=true;
			Show->Seek(Track.Begin);
			Lanes->Follow();
			Show->Play();
			// Camera playback leaves the timeline and switcher monitoring in place.
			if(Track.bCamera || !Show->Playing())return;
			if(!FApp::IsUnattended() && FSlateApplication::IsInitialized())
			{
				if(auto* Viewport=Show->GetWorld()->GetGameViewport())
				{
					if(auto Window=Viewport->GetWindow())
					{
						if(Window->IsWindowMinimized())Window->Restore();
						Window->BringToFront(true);
					}
				}
			}
			if(Host.IsValid() && Host->IsInViewport())Host->RemoveFromParent();
		}
		template<class T> void RehearsalTakes(const T& Track)
		{
			if(Track.Keys.IsEmpty() && Track.Alternates.IsEmpty())return;
			const auto Id=Track.Id;
			auto Box=SNew(SVerticalBox).IsEnabled_Lambda([this]{return Editable();});
			Inspector->AddSlot().Padding(0,12,0,3)[Box];
			Box->AddSlot().AutoHeight()[Label(TEXT("Rehearsal takes"),Mint,12)];
			const auto Timing=[this,&Track](const auto& Keys,bool Active){
				const auto Start=Keys[0].Seconds,End=Keys.Last().Seconds;
				FString Out=Show->Format(Start)+TEXT(" - ")+Show->Format(End);
				Out+=FString::Printf(TEXT("   /   %.2f s"),End-Start);
				if(!Active && !Track.Keys.IsEmpty())
					Out+=FString::Printf(TEXT("   /   end %+.2f s"),End-Track.Keys.Last().Seconds);
				return Out;
			};
			if(!Track.Keys.IsEmpty())
			{
				Box->AddSlot().AutoHeight().Padding(0,5,0,0)[TrackEdit(TEXT("Active take"),Track.ActiveTake,[this,Id](const FString& Value){
					if(!Show->NameTake(Id,Value))Warn(TEXT("Enter a unique take name, 1 to 80 characters."));
				})];
				Box->AddSlot().AutoHeight()[Hint(Timing(Track.Keys,true))];
			}
			Box->AddSlot().AutoHeight().Padding(0,6,0,0)[Hint(TEXT("Recording saves the previous track here. Compare finish times against the active track. Switch takes to check the same playhead position."))];
			for(int32 I=0;I<Track.Alternates.Num();++I)
			{
				const auto& Alt=Track.Alternates[I];
				const bool Confirm=RemoveIndex==I;
				auto Actions=SNew(SHorizontalBox);
				Actions->AddSlot().FillWidth(1)[Label(Alt.Name,White,10)];
				Actions->AddSlot().AutoWidth()[Button(Confirm?TEXT("Cancel"):TEXT("Use"),[this,Id,I,Confirm]{
					if(!Confirm)Show->SelectTake(Id,I);
					RemoveIndex=INDEX_NONE;bDirty=true;
				},TSAVDialog::Action)];
				Actions->AddSlot().AutoWidth().Padding(5,0)[Button(Confirm?TEXT("Delete take"):TEXT("Remove"),[this,Id,I,Confirm]{
					if(Confirm)Show->DeleteTake(Id,I);
					RemoveIndex=Confirm?INDEX_NONE:I;bDirty=true;
				},Confirm?TSAVDialog::Danger:Key)];
				Box->AddSlot().AutoHeight().Padding(0,9,0,2)[Actions];
				Box->AddSlot().AutoHeight()[Hint(Timing(Alt.Keys,false))];
			}
		}
		void CameraMoves(const FTSAVCameraTrack& Track)
		{
			if(Track.Keys.IsEmpty()){RehearsalTakes(Track);return;}
			const FGuid Id=Track.Id;
			const double Start=Track.Keys[0].Seconds;
			auto Form=SNew(SVerticalBox).IsEnabled_Lambda([this]{return Editable();});
			Inspector->AddSlot()[Form];
			auto Time=TrackEdit(TEXT("Track start   /   time or seconds"),Show->Format(Start),[this,Id,Start](const FString& Value){
				double At=0;
				if(TimeValue(Value,Start,At) && Show->ShiftCameraMoves(Id,At))Lanes->Reveal(At);
			});
			Form->AddSlot().AutoHeight()[Pair(Field(TEXT("Camera"),Label(Track.Name,Blue,11)),Time,.48f)];
			Form->AddSlot().AutoHeight().Padding(0,9,0,7)[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Go to start"),[this,Start]{Show->Seek(Start);Lanes->Follow();})]
				+SHorizontalBox::Slot().AutoWidth().Padding(6,0)[Button(TEXT("Play from start"),[this,Id]{Preview(Id);},Mint,
					TEXT("Play the full show from this camera's first recorded frame, including armed outputs."))]
				+SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Right)[Button(TEXT("Archive"),[this]{Prompt=EPrompt::Clear;bDirty=true;},TSAVDialog::Danger)]];
			if(Prompt!=EPrompt::None){ConfirmMovement(Form,Id,true);return;}
			Form->AddSlot().AutoHeight()[Hint(TEXT("Watch the camera feed in the video switcher. Drag a take to move this entire track, or enter a new start time."))];
			Form->AddSlot().AutoHeight().Padding(0,5,0,0)[Hint(TEXT("Recording again replaces only the time you record. Playback moves the virtual camera only."))];
			RehearsalTakes(Track);
		}
		TSharedRef<SWidget> PropMenu(FGuid Character)
		{
			auto Menu=SNew(SScrollBox);
			for(const FString Name:{FString(TEXT("Handheld microphone")),FString(TEXT("Tablet")),FString(TEXT("Presentation folder"))})
			{
				const FString Title=Name+FString::Printf(TEXT(" %d"),Show->GetData().Props.Num()+1);
				Option(Menu,TEXT("+ ")+Title,[this,Character,Title]{Show->GiveProp({},Character,Title);});
			}
			for(const auto& Prop:Show->GetData().Props)
			{
				const auto Id=Prop.Id;
				FString Owner=TEXT("Offstage");
				for(const auto& K:Prop.Keys)if(K.Seconds<=Show->Position()+.000001)
				{
					Owner=K.Label;
					for(const auto& Row:Show->GetData().Performers)if(Row.Id==K.Holder)Owner=Row.Name;
				}
				Menu->AddSlot().Padding(4,10,4,4)[Label(Prop.Name+TEXT(" / ")+Owner,Mint)];
				Option(Menu,TEXT("Give to selected character here"),[this,Id,Character]{Show->GiveProp(Id,Character,TEXT("Transfer"));});
				Menu->AddSlot()[Combo([]{return FString(TEXT("Place on a set piece here"));},[this,Id]{
					auto Pieces=SNew(SScrollBox);
					for(const auto& Entry:Show->PropTargets())Option(Pieces,Entry.Value,[this,Id,Entry]{Show->GiveProp(Id,Entry.Key,Entry.Value,true);});
					return Popup(Pieces,360);
				})];
				for(const auto& K:Prop.Keys)
					Option(Menu,TEXT("Remove handoff  /  ")+Show->Format(K.Seconds)+TEXT("  ")+K.Label,[this,Id,At=K.Seconds]{Show->RemovePropKey(Id,At);});
			}
			return Popup(Menu,365);
		}
		void Blocking(const FTrack& Track)
		{
			const auto Id=Track.Id;
			const bool Recorded=!Track.Keys.IsEmpty();
			const double Start=Recorded?Track.Keys[0].Seconds:0.;
			auto Form=SNew(SVerticalBox).IsEnabled_Lambda([this]{return Editable();});
			Inspector->AddSlot()[Form];
			auto Name=TrackEdit(TEXT("Character name"),Track.Name,[this,Id](const FString& Value){Show->RenamePerformer(Id,Value);});
			if(Recorded)
			{
				auto Time=TrackEdit(TEXT("Track start   /   time or seconds"),Show->Format(Start),[this,Id,Start](const FString& Value){
					double At=0;
					if(TimeValue(Value,Start,At) && Show->ShiftMovement(Id,At))Lanes->Reveal(At);
				});
				Form->AddSlot().AutoHeight()[Pair(Name,Time,.53f)];
			}
			else Form->AddSlot().AutoHeight()[Name];
			auto Actions=SNew(SHorizontalBox);
			Actions->AddSlot().AutoWidth()[Button(TEXT("Enter Blocking"),[this,Id]{BeginBlocking(Id);},Mint,TEXT("Take control in the 3D viewer at the playhead."))];
			if(Recorded)
			{
				Actions->AddSlot().AutoWidth().Padding(6,0)[Button(TEXT("Go to start"),[this,Start]{Show->Seek(Start);Lanes->Follow();})];
				Actions->AddSlot().AutoWidth()[Button(TEXT("Preview in 3D"),[this,Id]{Preview(Id);},TSAVDialog::Action,
					TEXT("Play the full show from this character's first recorded frame, including armed outputs."))];
			}
			Form->AddSlot().AutoHeight().Padding(0,9,0,7)[Actions];
			if(Prompt!=EPrompt::None){ConfirmMovement(Form,Id,false);return;}
			Form->AddSlot().AutoHeight()[Hint(TEXT("Walk with WASD and the mouse or both sticks. Record with R or gamepad A. Return with Esc or gamepad B."))];
			if(Recorded)Form->AddSlot().AutoHeight().Padding(0,4,0,0)[Hint(TEXT("A new take replaces only the time you record on this row."))];
			auto Manage=SNew(SHorizontalBox);
			if(Recorded)Manage->AddSlot().AutoWidth()[Button(TEXT("Archive"),[this]{Prompt=EPrompt::Clear;bDirty=true;})];
			Manage->AddSlot().AutoWidth().Padding(5,0)[Combo([]{return FString(TEXT("Props"));},[this,Id]{return PropMenu(Id);},Amber)];
			Manage->AddSlot().FillWidth(1).HAlign(HAlign_Right)[Button(TEXT("Remove character"),[this]{Prompt=EPrompt::Delete;bDirty=true;},TSAVDialog::Danger)];
			Form->AddSlot().AutoHeight().Padding(0,8,0,0)[Manage];
			RehearsalTakes(Track);
		}
		void ConfirmMovement(TSharedRef<SVerticalBox> Form,FGuid Id,bool bCamera)
		{
			const EPrompt Action=Prompt;
			const TCHAR* Clear=bCamera?TEXT("Archive the active camera take and clear playback?"):
				TEXT("Archive this take and return the character to its mark?");
			Form->AddSlot().AutoHeight()[Hint(Action==EPrompt::Delete?TEXT("Remove this character and all their recorded movement?"):
				Action==EPrompt::Clear?Clear:TEXT("MIDI output is armed. Playback will send MIDI cues."))];
			Form->AddSlot().AutoHeight().Padding(0,8,0,0)[Pair(
				Button(TEXT("Cancel"),[this]{Prompt=EPrompt::None;bDirty=true;}),
				Button(Action==EPrompt::Delete?TEXT("Remove character"):Action==EPrompt::Clear?TEXT("Archive take"):TEXT("Play with MIDI"),
					[this,Id,Action,bCamera]{
						if(Prompt!=Action || !Editable())return;
						if(Action==EPrompt::Preview){Preview(Id);return;}
						Prompt=EPrompt::None;
						WarningUntil=0;
						if(bCamera)Show->ClearCameraMoves(Id);
						else if(Action==EPrompt::Delete)Show->RemovePerformer(Id);
						else Show->ClearMovement(Id);
						bDirty=true;
					},TSAVDialog::Danger))];
		}
		void Details(const FCue& Item)
		{
			const auto Id=Item.Id;
			auto Form=SNew(SVerticalBox).IsEnabled_Lambda([this]{return Editable();});
			Inspector->AddSlot()[Form];
			Form->AddSlot().AutoHeight().Padding(0,0,0,10)[Pair(
				Edit(TEXT("Name"),Item.Name,[](FCue& Cue,const FString& Value){Cue.Name=Value;}),
				Edit(TEXT("Start   /   HH:MM:SS:FF or seconds"),Show->Format(Item.Seconds),
					[this](FCue& Cue,const FString& Value){TimeValue(Value,Cue.Seconds,Cue.Seconds);}),.55f)];
			Form->AddSlot().AutoHeight().Padding(0,0,0,8)[Combo([Item]{
				return FString(Item.bHoldBefore?TEXT("Hold for Go before this cue"):Item.bFixedTime?TEXT("Fixed show time"):TEXT("Flexible timing"));
			},[this,Item]{
				auto Choices=SNew(SScrollBox);
				auto Set=[this,Item](int32 Mode){
					auto Copy=Item; Copy.bHoldBefore=Mode==1; Copy.bFixedTime=Mode==2; Save(Copy);
				};
				Option(Choices,TEXT("Flexible / follow holds"),[Set]{Set(0);});
				Option(Choices,TEXT("Hold for Go / internal clock"),[Set]{Set(1);});
				Option(Choices,TEXT("Fixed / run during holds"),[Set]{Set(2);});
				return Popup(Choices);
			},Amber)];
			if(Item.Type==EType::Audio)
			{
				Form->AddSlot().AutoHeight()[Pair(
					Field(TEXT("Audio source"),Button(FPaths::GetCleanFilename(Item.Path),[this,Item]{Audio(Item);},Key,
						TEXT("Choose a replacement file. Current path: ")+Item.Path)),
					Edit(TEXT("Volume   /   0–100%"),Number(FMath::RoundToDouble(Item.Volume*10000.)/100.),[this](FCue& Cue,const FString& Value){
						double Level=0;
						if(!TSAVCalc::Evaluate(Value,Cue.Volume*100,Level) || Level<0 || Level>100)Warn(TEXT("Use a volume between 0 and 100%."));
						else Cue.Volume=float(Level/100.);
					}),.67f)];
				Form->AddSlot().AutoHeight().Padding(0,6)[Hint(TEXT("Keep the file at its original path. Click its name to relink."))];
			}
			else if(Item.Type==EType::Midi)
			{
				Form->AddSlot().AutoHeight().Padding(0,0,0,9)[Pair(
					Field(TEXT("Message"),Combo([Item]{return MidiAction(Item.Action);},[this,Id]{return MidiActions(Id);})),
					Numeric(Item,TEXT("Channel   /   1–16"),&FCue::Channel))];
				auto Values=SNew(SHorizontalBox);
				const bool Note=Item.Action==TEXT("Note");
				Values->AddSlot().FillWidth(1)[Numeric(Item,Note?TEXT("Note   /   0–127"):Item.Action==TEXT("CC")?TEXT("Controller   /   0–127"):TEXT("Program   /   0–127"),&FCue::Data1)];
				if(Item.Action!=TEXT("Program"))
					Values->AddSlot().FillWidth(1).Padding(8,0,0,0)[Numeric(Item,Note?TEXT("Velocity   /   1–127"):TEXT("Value   /   0–127"),&FCue::Data2)];
				if(Note)Values->AddSlot().FillWidth(1).Padding(8,0,0,0)[Numeric(Item,TEXT("Gate   /   0.01–60 s"),&FCue::Gate)];
				Form->AddSlot().AutoHeight()[Values];
			}
			else
			{
				const bool Video=Item.Type==EType::Video;
				FString Name=TEXT("Missing target");
				for(const auto& Choice:Video?Show->VideoChoices():Show->LightingChoices())
				{
					if(Video && Choice.SwitcherId==Item.SwitcherId && !Item.InputId.IsValid())
					{
						FString Router,Input;
						if(!Choice.Name.Split(TEXT(" / "),&Router,&Input))Router=Choice.Name;
						Name=Router+TEXT(" / ")+Item.Action;break;
					}
					if(Video?(Choice.SwitcherId==Item.SwitcherId && Choice.InputId==Item.InputId):
						(Choice.StackId==Item.StackId && Choice.SceneId==Item.SceneId)){Name=Choice.Name;break;}
				}
				auto Target=Field(Video?TEXT("Switcher and input"):TEXT("Lighting stack and scene"),
					Combo([Name]{return Name;},[this,Id,Video]{return Targets(Video,Id);},Video?Blue:Amber));
				if(Video && Item.InputId.IsValid())
					Form->AddSlot().AutoHeight()[Pair(Target,Field(TEXT("Route to"),Combo([Item]{return Item.Action;},[this,Item]{
						auto Menu=SNew(SScrollBox);
						for(const TCHAR* Bus:{TEXT("Program"),TEXT("Preview"),TEXT("Aux 1"),TEXT("Aux 2")})
							Option(Menu,Bus,[this,Item,Bus]{auto Updated=Item;Updated.Action=Bus;Save(Updated);});
						return Popup(Menu,148);
					})),.68f)];
				else Form->AddSlot().AutoHeight()[Target];
			}
			Form->AddSlot().AutoHeight().Padding(0,12,0,0)[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("To playhead"),[this,Item]{auto Copy=Item;Copy.Seconds=Show->Position();Save(Copy);})]
				+SHorizontalBox::Slot().AutoWidth().Padding(5,0)[Button(TEXT("Locate"),[this,Item]{if(!Show->Chase()){Show->Seek(Item.Seconds);Lanes->Follow();}})]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Duplicate"),[this,Item]{
					auto Copy=Item;Copy.Id=FGuid::NewGuid();Copy.Seconds=Show->Position();Save(Copy);
				},Key,TEXT("Copy this cue at the current playhead"))]
				+SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Right)[Button(TEXT("Delete"),[this,Id]{Show->RemoveCue(Id);},TSAVDialog::Danger)]];
			Inspector->AddSlot().Padding(0,10,0,0)[BindingRow(TEXT("Cue"),TEXT("MIDI   /   Play from cue"),Id)];
		}

		TSharedRef<SWidget> BindingRow(FString Action,const FString& Title,FGuid Id={})
		{
			return SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(.42f).VAlign(VAlign_Center)[Label(Title,Lilac)]
				+SHorizontalBox::Slot().FillWidth(.43f)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
					.ButtonColorAndOpacity(Key).ContentPadding(FMargin(8,6)).HAlign(HAlign_Center)
					.ToolTipText(Txt(TEXT("Arm MIDI input in MIDI setup, click here and send a note, control or program change.")))
					.OnClicked_Lambda([this,Action,Id]{
						if(Show.IsValid())
						{
							if(Show->Armed(true))Show->Learn(Action,Id);
							else {bMidi=true; bDirty=true; Inspector->ScrollToStart();Warn(TEXT("Select an input and arm it before learning a trigger."));}
						}
						return FReply::Handled();
					})
					[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(White).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						.Text_Lambda([this,Action,Id]{return Show.IsValid()?Txt(Show->Binding(Action,Id)):FText::GetEmpty();})]]
				+SHorizontalBox::Slot().AutoWidth().Padding(6,0,0,0)[Button(TEXT("Clear"),[this,Action,Id]{Show->Forget(Action,Id);})];
		}
		TSharedRef<SWidget> PortRow(bool Input)
		{
			return SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(78)[Label(Input?TEXT("Input"):TEXT("Output"),Lilac)]]
				+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[Combo([this,Input]{
					const FString Current=Show->Port(Input);
					return Current.IsEmpty()?FString(TEXT("Choose a port")):Current;
				},[this,Input]{
					auto Menu=SNew(SScrollBox);
					auto Ports=Show->MidiPorts(Input);
					if(Ports.IsEmpty())Menu->AddSlot().Padding(8)[Hint(TEXT("No available MIDI ports. Connect a device or install a virtual MIDI port, then reopen this list."))];
					const auto Current=Show->Port(Input);
					if(!Current.IsEmpty() && !Ports.Contains(Current))Menu->AddSlot().Padding(8)[Hint(TEXT("Unavailable   /   ")+Current)];
					for(const auto& Port:Ports)Option(Menu,Port,[this,Port,Input]{Show->SelectPort(Input,Port);});
					if(!Current.IsEmpty())Option(Menu,TEXT("Disconnect"),[this,Input]{Show->SelectPort(Input,FString());});
					return Popup(Menu);
				})]
				+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(112)
					[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(8,7)).HAlign(HAlign_Center)
						.ButtonColorAndOpacity_Lambda([this,Input]{return FSlateColor(Show.IsValid()&&Show->Armed(Input)?TSAVDialog::Danger:TSAVDialog::Action);})
						.IsEnabled_Lambda([this,Input]{return Show.IsValid()&&!Show->Port(Input).IsEmpty();})
						.OnClicked_Lambda([this,Input]{if(Show.IsValid())Show->Arm(Input,!Show->Armed(Input));return FReply::Handled();})
						[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(White).Text_Lambda([this,Input]{
							return Txt(FString(Show.IsValid()&&Show->Armed(Input)?TEXT("Disarm "):TEXT("Arm "))+(Input?TEXT("input"):TEXT("output")));
						})]]];
		}
		void MidiSetup()
		{
			for(bool Input:{true,false}) Inspector->AddSlot().Padding(0,0,0,5)[PortRow(Input)];
			Inspector->AddSlot().Padding(0,5,0,9)[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,10,0)
					[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,7))
						.IsEnabled_Lambda([this]{return Show.IsValid()&&(Show->Armed(true)||Show->Chase());})
						.ButtonColorAndOpacity_Lambda([this]{return FSlateColor(Show.IsValid()&&Show->Chase()?TSAVDialog::Action:Key);})
						.OnClicked_Lambda([this]{if(Show.IsValid())Show->SetChase(!Show->Chase());return FReply::Handled();})
						[SNew(STextBlock).ColorAndOpacity(White).Font(Font(10)).Text_Lambda([this]{
							return Txt(Show.IsValid()&&Show->Chase()?TEXT("Stop MTC chase"):TEXT("Chase MIDI timecode"));
						})]]
				+SHorizontalBox::Slot().FillWidth(1)[Hint(TEXT("Arm input for Start, Continue and Stop. Click Learn, then send a MIDI message."))]];
			for(const TCHAR* Action:{TEXT("Play"),TEXT("Pause"),TEXT("Stop"),TEXT("Next")})
				Inspector->AddSlot().Padding(0,0,0,4)[BindingRow(Action,Action)];
			if(!bCast && Selected.IsValid())Inspector->AddSlot().Padding(0,0,0,4)[BindingRow(TEXT("Cue"),TEXT("Play from selected cue"),Selected)];
			Inspector->AddSlot().Padding(0,6)[Hint(TEXT("For Resolume or Companion, choose a virtual output port and listen to that port in the other app. Match channel, message and number. Use separate ports for input and output to avoid feedback."))];
		}
	};
}

TSharedRef<SWidget> UTSAVTimelineWidget::RebuildWidget()
{
	return SNew(TSAVTimelineUI::SPanel).Timeline(GetWorld()?GetWorld()->GetSubsystem<UTSAVTimeline>():nullptr).Owner(this);
}
