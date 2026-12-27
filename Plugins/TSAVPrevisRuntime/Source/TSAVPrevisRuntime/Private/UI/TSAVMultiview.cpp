// Copyright TSAV. All Rights Reserved.
#include "TSAVMultiview.h"

#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "TSAVDialogStyle.h"
#include "TSAVVideoSwitcher.h"
#include "UObject/StrongObjectPtr.h"
#include "Video/TSAVCameraActor.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVMultiview
{
	static const FLinearColor Live(.64f,.026f,.044f), Next(.02f,.78f,.41f), Selected(.08f,.72f,.98f);
	static FSlateFontInfo Font(int32 Size) {return FCoreStyle::GetDefaultFontStyle("Bold",Size);}

	TArray<const FTSAVVideoInput*> OrderedInputs(const ATSAVVideoSwitcher& Router)
	{
		TArray<const FTSAVVideoInput*> Feeds;
		for (const auto& Input:Router.Inputs)
			if (Input.Kind==ETSAVVideoInputKind::CameraFeed && Input.InputId.IsValid() && !Input.NotesOwnerId.IsValid())
				Feeds.Add(&Input);
		if (!Router.MultiviewOrder.IsEmpty())
		{
			const auto Rank=[&](const FTSAVVideoInput& Input){
				const int32 Index=Router.MultiviewOrder.IndexOfByKey(Input.InputId);
				return Index==INDEX_NONE?MAX_int32:Index;
			};
			Feeds.StableSort([&](const FTSAVVideoInput& A,const FTSAVVideoInput& B){return Rank(A)<Rank(B);});
		}
		return Feeds;
	}

	struct FTile
	{
		FGuid Id;
		FString Name;
		TWeakObjectPtr<ATSAVCameraActor> Camera;
		TStrongObjectPtr<UTexture> Texture;
		FSlateBrush Brush;
		bool bProxy=false;
		FVector2D Position=FVector2D::ZeroVector;
		FTile() { Brush.DrawAs=ESlateBrushDrawType::Image; }
	};

	// Detached views can share a local player. Only the last view to close
	// should release that player's request on a particular camera.
	using FLease=TPair<TWeakObjectPtr<APlayerController>,TWeakObjectPtr<ATSAVCameraActor>>;
	static TMap<FLease,int32> ViewCounts;
	static void Monitor(APlayerController* Owner,ATSAVCameraActor* Camera,bool bEnable)
	{
		const FLease Lease(Owner,Camera);
		if (bEnable)
		{
			if (++ViewCounts.FindOrAdd(Lease)==1) Camera->SetTSAVRealtimeCapture(Owner,true);
		}
		else if (auto* Count=ViewCounts.Find(Lease); Count && --*Count==0)
		{
			ViewCounts.Remove(Lease);
			Camera->SetTSAVRealtimeCapture(Owner,false);
		}
	}
}

class STSAVMultiviewGrid final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STSAVMultiviewGrid) {} SLATE_END_ARGS()

	void Construct(const FArguments&,const STSAVMultiview::FArguments& Args)
	{
		Router=Args._Router;
		Owner=Args._Owner;
		Selection=Args._Selected;
		Secondary=Args._Secondary;
		Controlling=Args._Controlling;
		Recording=Args._Recording;
		Select=Args._OnSelect;
		SetCanTick(true);
		SetClipping(EWidgetClipping::ClipToBounds);
		// A hidden or detached tab stops receiving Slate ticks. Stop rendering
		// its cameras even when the window keeps the widget alive.
		LastPaint=FPlatformTime::Seconds();
		Timer=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this,&STSAVMultiviewGrid::CheckVisibility),.25f);
	}
	virtual ~STSAVMultiviewGrid() override
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Timer);
		ReleaseFeeds();
	}
	void ReleaseFeeds()
	{
		for (const auto& Camera:Active)
			if (Owner.IsValid() && Camera.IsValid()) TSAVMultiview::Monitor(Owner.Get(),Camera.Get(),false);
		Active.Reset();
		Tiles.Reset();
		NextRefresh=0.;
		Pressed.Invalidate();
		Hover.Invalidate();
		bDragging=false;
	}
	bool CanArrange() const
	{
		const auto* Identity=Router.IsValid()?Router->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
		return Router.IsValid() && (!Identity || !Identity->bLocked);
	}
	FText BudgetLabel() const
	{
		if (!Router.IsValid() || !Router->TileWidth) return FText::FromString(TEXT("Background   /   Full"));
		return FText::FromString(FString::Printf(TEXT("Background   /   %d px"),Router->TileWidth));
	}
	FText RateLabel() const
	{
		return FText::FromString(Router.IsValid() && Router->TileWidth?
			FString::Printf(TEXT("%d fps"),Router->TileRate):FString(TEXT("Live")));
	}
	FText FrameTime() const {return FText::FromString(FString::Printf(TEXT("%.1f ms"),FrameMs));}
	FReply ChangeBudget(bool bRate)
	{
		if (!CanArrange()) return FReply::Handled();
		auto* R=Router.Get();
		const auto Before=R->CaptureTSAVState();
		if (bRate)
		{
			if (!R->TileWidth) return FReply::Handled();
			R->TileRate=R->TileRate==5?10:R->TileRate==10?15:R->TileRate==15?30:5;
		}
		else R->TileWidth=R->TileWidth==320?640:R->TileWidth==640?960:R->TileWidth==960?0:320;
		if (auto* Game=R->GetGameInstance())
			if (auto* History=Game->GetSubsystem<UTSAVCommandSubsystem>())
				History->CommitAppliedActorState(R,Before,FText::FromString(TEXT("Multiview background budget")));
		NextRefresh=0.;
		return FReply::Handled();
	}
	bool CanReset() const { return CanArrange() && !Router->MultiviewOrder.IsEmpty(); }
	FReply ResetOrder()
	{
		if (CanReset()) SaveOrder({});
		return FReply::Handled();
	}
	FText Hint() const
	{
		if (!Router.IsValid()) return FText::FromString(TEXT("Switcher unavailable"));
		if (Tiles.IsEmpty()) return FText::FromString(TEXT("Connect camera inputs in the video switcher."));
		if (bDragging) return FText::FromString(TEXT("Release on another camera to swap positions."));
		if (Recording.Get(false)) return FText::FromString(TEXT("Recording camera move. Keep or cancel the take before changing cameras."));
		if (Controlling.Get(false)) return FText::FromString(CanArrange() && Tiles.Num()>1?
			TEXT("Click to control     /     D-pad up next, down previous     /     Drag to swap positions"):
			TEXT("Click to control     /     D-pad up next, down previous"));
		if (!CanArrange()) return FText::FromString(TEXT("Select a camera to control it. Unlock the switcher to arrange tiles."));
		return FText::FromString(FString::Printf(TEXT("%d %s     /     Click to select%s"),Tiles.Num(),
			Tiles.Num()==1?TEXT("camera"):TEXT("cameras"),Tiles.Num()>1?TEXT("     /     Drag to swap positions"):TEXT("")));
	}
	virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(720,405);}
	virtual void Tick(const FGeometry& G,double Time,float Delta) override
	{
		SLeafWidget::Tick(G,Time,Delta);
		if (!Router.IsValid() || !Owner.IsValid()) {ReleaseFeeds();return;}
		if (Time>=NextRefresh)
		{
			Refresh();
			NextRefresh=Time+.2;
		}
		// Source membership is refreshed periodically. Route and controller
		// priority are evaluated every frame, including through detached desks.
		const auto Program=Router->GetBusInputId(TEXT("Program")), Preview=Router->GetBusInputId(TEXT("Preview"));
		const FGuid First=Controlling.Get(false)?Selection.Get(FGuid()):FGuid();
		const auto Second=Secondary.Get(FGuid());
		TSet<TWeakObjectPtr<ATSAVCameraActor>> Full;
		for (const auto& Tile:Tiles)
			if (Tile->Camera.IsValid() && Tile->Camera->GetTSAVVideoTexture() &&
				(!Router->TileWidth || Tile->Id==Program || Tile->Id==Preview || Tile->Id==First || Tile->Id==Second))
				Full.Add(Tile->Camera);
		for (const auto& Camera:Active)
			if (Camera.IsValid() && !Full.Contains(Camera)) TSAVMultiview::Monitor(Owner.Get(),Camera.Get(),false);
		for (const auto& Camera:Full)
			if (!Active.Contains(Camera)) TSAVMultiview::Monitor(Owner.Get(),Camera.Get(),true);
		Active=MoveTemp(Full);
		for (const auto& Tile:Tiles)
		{
			auto* Source=Tile->Camera.Get();
			auto* Texture=Source?Source->SampleMonitor(Router->TileWidth,Router->TileRate,Time):nullptr;
			Tile->bProxy=Texture && Texture!=Source->GetTSAVVideoTexture();
			if (Texture!=Tile->Texture.Get())
			{
				Tile->Texture.Reset(Texture);
				Tile->Brush.SetResourceObject(Texture);
			}
		}
		FrameMs=FrameMs>0?FMath::Lerp(FrameMs,double(Delta)*1000.,.08):double(Delta)*1000.;
		Arrange(G.GetLocalSize());
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,
		int32 Layer,const FWidgetStyle&,bool) const override
	{
		using namespace TSAVMultiview;
		LastPaint=FPlatformTime::Seconds();
		const auto Program=Router.IsValid()?Router->GetBusInputId(TEXT("Program")):FGuid();
		const auto Preview=Router.IsValid()?Router->GetBusInputId(TEXT("Preview")):FGuid();
		const auto Chosen=Selection.Get(FGuid());
		const auto Second=Secondary.Get(FGuid());
		const bool bControl=Controlling.Get(false), bRecording=Recording.Get(false);
		const auto* Solid=FCoreStyle::Get().GetBrush("WhiteBrush");
		auto Rect=[&G](double X,double Y,double W,double H){
			return G.ToPaintGeometry(FVector2f(W,H),FSlateLayoutTransform(FVector2f(X,Y)));
		};
		auto Box=[&](int32 Z,double X,double Y,double W,double H,FLinearColor Color){
			if (W>0 && H>0) FSlateDrawElement::MakeBox(Out,Layer+Z,Rect(X,Y,W,H),Solid,ESlateDrawEffect::None,Color);
		};
		auto Text=[&](int32 Z,double X,double Y,const FString& Caption,FLinearColor Color,int32 Size){
			FSlateDrawElement::MakeText(Out,Layer+Z,Rect(X,Y,TileSize.X,22),Caption,Font(Size),ESlateDrawEffect::None,Color);
		};
		if (Tiles.IsEmpty())
		{
			Text(1,12,20,TEXT("No camera feeds"),TSAVDialog::Muted,13);
			return Layer+1;
		}
		if (TileSize.X<40 || TileSize.Y<42) return Layer;
		for (int32 I=0;I<Tiles.Num();++I)
		{
			const auto& Tile=*Tiles[I];
			const bool bProgram=Tile.Id==Program, bPreview=Tile.Id==Preview;
			const bool bHot=Tile.Id==Hover, bSelected=Tile.Id==Chosen;
			const bool bDrop=bDragging && bHot && Tile.Id!=Pressed;
			const double X=Tile.Position.X,Y=Tile.Position.Y,W=TileSize.X,H=TileSize.Y;
			const double Bar=Y+H-Footer;
			const FLinearColor Border=bDrop?Selected:bProgram?Live:bPreview?Next:bSelected?Selected:bHot?TSAVDialog::Muted:TSAVDialog::Surface;
			Box(0,X,Y,W,H,Border);
			Box(1,X+2,Y+2,W-4,H-4,FLinearColor::Black);
			if (Tile.Texture.IsValid() && Tile.Camera.IsValid())
			{
				const auto Res=Tile.Camera->OutputResolution;
				const double Aspect=double(FMath::Max(1,Res.X))/FMath::Max(1,Res.Y);
				const double ImageW=FMath::Min(W-4,(H-Footer-2)*Aspect), ImageH=ImageW/Aspect;
				FSlateDrawElement::MakeBox(Out,Layer+2,Rect(X+(W-ImageW)*.5,Y+2+(H-Footer-2-ImageH)*.5,ImageW,ImageH),
					&Tile.Brush,ESlateDrawEffect::IgnoreTextureAlpha,FLinearColor::White);
			}
			else Text(2,X+10,Y+10,TEXT("No signal"),TSAVDialog::Muted,10);
			Box(3,X+2,Bar,W-4,Footer-2,bSelected?TSAVDialog::Action:TSAVDialog::Panel);
			const int32 Points=Footer>=28?10:9;
			const double TextY=Bar+(Footer-2)*.5-(Points==10?9:8);
			Text(4,X+8,TextY,FString::Printf(TEXT("%02d"),I+1),bSelected?Selected:TSAVDialog::Muted,Points);
			double Right=X+W-6;
			auto Badge=[&](const TCHAR* Caption,FLinearColor Fill,FLinearColor Foreground){
				if (Right-X<83) return;
				Right-=38;
				Box(4,Right,Bar+3,38,Footer-8,Fill);
				Text(5,Right+5,Bar+(Footer-2)*.5-8,Caption,Foreground,9);
				Right-=4;
			};
			if (bProgram) Badge(TEXT("PGM"),Live,FLinearColor::White);
			if (bPreview) Badge(TEXT("PVW"),Next,TSAVDialog::Chrome);
			if (Tile.bProxy) Badge(TEXT("LOW"),TSAVDialog::Surface,TSAVDialog::Muted);
			if (Tile.Id==Second) Badge(bRecording?TEXT("B R"):TEXT("OP B"),bRecording?Live:Selected,bRecording?FLinearColor::White:TSAVDialog::Chrome);
			if (bSelected && bControl) Badge(Second.IsValid()?(bRecording?TEXT("A R"):TEXT("OP A")):
				bRecording?TEXT("REC"):TEXT("CTRL"),bRecording?Live:Selected,bRecording?FLinearColor::White:TSAVDialog::Chrome);
			if (Right>X+35)
			{
				Out.PushClip(FSlateClippingZone(Rect(X+32,Bar,Right-X-33,Footer-2)));
				Text(4,X+32,TextY,Tile.Name,TSAVDialog::Label,Points);
				Out.PopClip();
			}
			if (bSelected) Box(5,X+2,Bar,3,Footer-2,Selected);
			if (bDragging && (Tile.Id==Pressed || bDrop))
			{
				Box(6,X+2,Y+2,W-4,H-Footer-2,FLinearColor(.005f,.018f,.03f,.65f));
				Text(7,X+10,Y+10,bDrop?TEXT("Swap here"):TEXT("Moving"),Selected,11);
			}
		}
		return Layer+7;
	}

	virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
	{
		if (E.GetEffectingButton()!=EKeys::LeftMouseButton) return FReply::Unhandled();
		Start=G.AbsoluteToLocal(E.GetScreenSpacePosition());
		Pressed=Hit(Start);
		if (!Pressed.IsValid()) return FReply::Unhandled();
		bDragging=false;
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
	{
		const auto Here=G.AbsoluteToLocal(E.GetScreenSpacePosition());
		Hover=Hit(Here);
		if (!HasMouseCapture()) return FReply::Unhandled();
		if ((Here-Start).SizeSquared()>25. && Tiles.Num()>1 && CanArrange()) bDragging=true;
		return FReply::Handled();
	}
	virtual void OnMouseLeave(const FPointerEvent& E) override
	{
		Hover.Invalidate();
		SLeafWidget::OnMouseLeave(E);
	}
	virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& E) override
	{
		if (!HasMouseCapture() || E.GetEffectingButton()!=EKeys::LeftMouseButton) return FReply::Unhandled();
		const auto To=Hit(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
		if (bDragging && To.IsValid() && To!=Pressed && CanArrange())
		{
			TArray<FGuid> Order;
			for (const auto& Tile:Tiles) Order.Add(Tile->Id);
			const int32 A=Order.IndexOfByKey(Pressed),B=Order.IndexOfByKey(To);
			if (A!=INDEX_NONE && B!=INDEX_NONE) {Order.Swap(A,B);SaveOrder(Order);}
		}
		else if (!bDragging && To.IsValid() && To==Pressed && Select) Select(To);
		return FReply::Handled().ReleaseMouseCapture();
	}
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& E) override
	{
		Pressed.Invalidate();
		bDragging=false;
		SLeafWidget::OnMouseCaptureLost(E);
	}

private:
	TWeakObjectPtr<ATSAVVideoSwitcher> Router;
	TWeakObjectPtr<APlayerController> Owner;
	TAttribute<FGuid> Selection,Secondary;
	double FrameMs=0.;
	TAttribute<bool> Controlling,Recording;
	TFunction<void(FGuid)> Select;
	TArray<TSharedPtr<TSAVMultiview::FTile>> Tiles;
	TSet<TWeakObjectPtr<ATSAVCameraActor>> Active;
	FTSTicker::FDelegateHandle Timer;
	double NextRefresh=0.,Footer=28.;
	mutable double LastPaint=0.;
	FVector2D TileSize=FVector2D::ZeroVector,Start=FVector2D::ZeroVector;
	FGuid Pressed,Hover;
	bool bDragging=false;

	bool CheckVisibility(float)
	{
		if (FPlatformTime::Seconds()-LastPaint>.5 && !Tiles.IsEmpty()) ReleaseFeeds();
		return true;
	}
	void SaveOrder(const TArray<FGuid>& Order)
	{
		auto* Device=Router.Get();
		if (!CanArrange() || Order==Device->MultiviewOrder) return;
		const FString Before=Device->CaptureTSAVState();
		if (!Device->SetMultiviewOrder(Order)) return;
		if (auto* Game=Device->GetGameInstance())
			if (auto* History=Game->GetSubsystem<UTSAVCommandSubsystem>())
				History->CommitAppliedActorState(Device,Before,FText::FromString(TEXT("Arrange camera multiview")));
		NextRefresh=0.;
	}
	FGuid Hit(FVector2D P) const
	{
		for (const auto& Tile:Tiles)
		{
			const auto D=P-Tile->Position;
			if (D.X>=0. && D.Y>=0. && D.X<TileSize.X && D.Y<TileSize.Y) return Tile->Id;
		}
		return {};
	}
	void Arrange(FVector2D Area)
	{
		const int32 N=Tiles.Num();
		if (!N) return;
		constexpr double Gap=8.,Aspect=16./9.;
		Footer=Area.Y<420?24.:29.;
		// Pick the column count that gives each uncropped image the most space.
		double Best=0.;
		int32 Columns=1;
		for (int32 C=1; C<=N; ++C)
		{
			const int32 Rows=FMath::DivideAndRoundUp(N,C);
			const double Width=FMath::Min((Area.X+Gap)/C-Gap-4.,((Area.Y+Gap)/Rows-Gap-Footer-2.)*Aspect);
			if (Width>Best) {Best=Width; Columns=C;}
		}
		TileSize=FVector2D(Best+4.,Best/Aspect+Footer+2.);
		const int32 Rows=FMath::DivideAndRoundUp(N,Columns);
		const double Top=(Area.Y+Gap-Rows*(TileSize.Y+Gap))*.5;
		for (int32 I=0;I<N;++I)
		{
			const int32 Row=I/Columns,Count=FMath::Min(Columns,N-Row*Columns);
			const double Left=(Area.X+Gap-Count*(TileSize.X+Gap))*.5;
			Tiles[I]->Position=FVector2D(Left+I%Columns*(TileSize.X+Gap),Top+Row*(TileSize.Y+Gap));
		}
	}
	void Refresh()
	{
		TArray<TSharedPtr<TSAVMultiview::FTile>> NextTiles;
		for (const auto* Feed:TSAVMultiview::OrderedInputs(*Router.Get()))
		{
			const auto& Input=*Feed;
			const auto* Existing=Tiles.FindByPredicate([&](const auto& Tile){return Tile->Id==Input.InputId;});
			auto Tile=Existing?*Existing:MakeShared<TSAVMultiview::FTile>();
			Tile->Id=Input.InputId;
			auto* Camera=Cast<ATSAVCameraActor>(Input.ProviderActor.Get());
			if (!IsValid(Camera) && Input.ProviderId.IsValid())
				for (TActorIterator<ATSAVCameraActor> It(Router->GetWorld()); It; ++It)
					if (It->CameraId==Input.ProviderId) {Camera=*It;break;}
			Tile->Camera=Camera;
			Tile->Name=IsValid(Camera)?Camera->GetTSAVVideoSourceName().ToString():Input.Label.ToString();
			NextTiles.Add(Tile);
		}
		Tiles=MoveTemp(NextTiles);
	}
};

void STSAVMultiview::Construct(const FArguments& Args)
{
	Grid=SNew(STSAVMultiviewGrid,Args);
	ChildSlot[SNew(SVerticalBox)
		+SVerticalBox::Slot().FillHeight(1)[Grid.ToSharedRef()]
		+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)
		[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
			[SNew(STextBlock).Font(TSAVMultiview::Font(10)).ColorAndOpacity(TSAVDialog::Muted)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis).Text(Grid.Get(),&STSAVMultiviewGrid::Hint)]
			+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10,0,8,0)
			[SNew(STextBlock).Font(TSAVMultiview::Font(10)).ColorAndOpacity(TSAVDialog::Muted)
				.Text(Grid.Get(),&STSAVMultiviewGrid::FrameTime).ToolTipText(FText::FromString(TEXT("Smoothed application frame time")))]
			+SHorizontalBox::Slot().AutoWidth().Padding(4,0,0,0)
			[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,7))
				.ButtonColorAndOpacity(TSAVDialog::Surface).OnClicked(Grid.Get(),&STSAVMultiviewGrid::ChangeBudget,false)
				.IsEnabled(Grid.Get(),&STSAVMultiviewGrid::CanArrange)
				.ToolTipText(FText::FromString(TEXT("Cycle background width cap: 320, 640, 960 or Full. LOW marks reduced tiles. Output and controlled feeds stay at full quality.")))
				[SNew(STextBlock).Font(TSAVMultiview::Font(10)).ColorAndOpacity(TSAVDialog::Label)
					.Text(Grid.Get(),&STSAVMultiviewGrid::BudgetLabel)]]
			+SHorizontalBox::Slot().AutoWidth().Padding(4,0,0,0)
			[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,7))
				.ButtonColorAndOpacity(TSAVDialog::Surface).OnClicked(Grid.Get(),&STSAVMultiviewGrid::ChangeBudget,true)
				.IsEnabled(Grid.Get(),&STSAVMultiviewGrid::CanArrange)
				.ToolTipText(FText::FromString(TEXT("Cycle background rate: 5, 10, 15 or 30 fps. Full uses live capture.")))
				[SNew(STextBlock).Font(TSAVMultiview::Font(10)).ColorAndOpacity(TSAVDialog::Label)
					.Text(Grid.Get(),&STSAVMultiviewGrid::RateLabel)]]
			+SHorizontalBox::Slot().AutoWidth().Padding(10,0,0,0)
			[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(13,7))
				.ButtonColorAndOpacity(TSAVDialog::Surface).OnClicked(Grid.Get(),&STSAVMultiviewGrid::ResetOrder)
				.IsEnabled(Grid.Get(),&STSAVMultiviewGrid::CanReset)
				.ToolTipText(FText::FromString(TEXT("Restore the switcher's camera order.")))
				[SNew(STextBlock).Font(TSAVMultiview::Font(10)).ColorAndOpacity(TSAVDialog::Label)
					.Text(FText::FromString(TEXT("Reset layout")))]]]];
}

void STSAVMultiview::ReleaseFeeds()
{
	if (Grid) Grid->ReleaseFeeds();
}
