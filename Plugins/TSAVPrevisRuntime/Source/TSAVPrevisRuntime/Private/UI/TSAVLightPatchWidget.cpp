// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVLightPatchWidget.h"
#include "Project/TSAVProjectSubsystem.h"
#include "UI/TSAVCalculation.h"

#include "TSAVPrevisRuntime.h"
#include "TSAVDMXFixture.h"
#include "TSAVDMXFixtureCatalog.h"
#include "TSAVDMXPatchPlan.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Lighting/TSAVArtChannels.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UI/TSAVDialogStyle.h"
#include "UI/TSAVLightConsoleWidget.h"
#include "UI/TSAVLightingMenu.h"
#include "UI/TSAVLightPanel.h"
#include "UI/TSAVMainWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVPatchUI
{
	using FProfile=FTSAVDMXFixtureDefinition;
	using FRange=TSAVDMXPatchPlan::FRange;
	using FHead=TWeakObjectPtr<ATSAVDMXFixture>;
	static const FLinearColor Ink(.013f,.024f,.041f),Panel(.03f,.05f,.078f),Button(.08f,.13f,.18f),
		Active(.035f,.235f,.22f),White(.89f,.94f,1),Muted(.55f,.69f,.78f),Mint(.16f,.87f,.74f),Amber(1,.66f,.29f);
	static const FLinearColor Palette[]={{.28f,.55f,1.f},{1.f,.59f,.19f},{1.f,.34f,.56f},{.69f,.46f,1.f},
		{.14f,.79f,.73f},{.91f,.85f,.27f},{.59f,.89f,.39f},{.33f,.76f,1.f}};
	static FSlateFontInfo Font(int32 Size=10,bool Bold=true){return FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Size);}
	static const FSlateBrush* Solid(){return FCoreStyle::Get().GetBrush("WhiteBrush");}
	static FText Txt(const FString& Value){return FText::FromString(Value);}
	static TSharedRef<STextBlock> Label(const FString& Value,FLinearColor Color=White,int32 Size=10)
	{
		return SNew(STextBlock).Text(Txt(Value)).ColorAndOpacity(Color).Font(Font(Size)).OverflowPolicy(ETextOverflowPolicy::Ellipsis);
	}
	static TSharedRef<SButton> Action(const FString& Value,TFunction<void()> Run,TFunction<bool()> On={})
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(9,8)).HAlign(HAlign_Center)
			.ButtonColorAndOpacity_Lambda([On]{return FSlateColor(On && On()?Mint:Button);})
			.OnClicked_Lambda([Run=MoveTemp(Run)]{Run();return FReply::Handled();})
			[SNew(STextBlock).Text(Txt(Value)).Font(Font()).ColorAndOpacity_Lambda([On]{return FSlateColor(On && On()?Ink:White);})];
	}
}

TSharedRef<SWidget> TSAVLightingMenu::Button(TWeakObjectPtr<UTSAVMainWidget> Owner)
{
	using namespace TSAVPatchUI;
	return SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,8))
		.ButtonColorAndOpacity(TSAVPatchUI::Button)
		.OnGetMenuContent_Lambda([Owner]()->TSharedRef<SWidget>
		{
			auto Rows=SNew(SVerticalBox);
			TSAVLightingMenu::Entries([&](const FText& Caption,ETSAVMenuAction Item)
			{
				Rows->AddSlot().AutoHeight().Padding(1)[Action(Caption.ToString(),[Owner,Item]
				{
					FSlateApplication::Get().DismissAllMenus();
					if(Owner.IsValid())Owner->LightingAction(Item);
				})];
			});
			return SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Ink).Padding(5)
				[SNew(SBox).WidthOverride(310).MaxDesiredHeight(440)[SNew(SScrollBox)+SScrollBox::Slot()[Rows]]];
		})
		.ButtonContent()[Label(TEXT("Lighting"),White,11)];
}

namespace TSAVPatchUI
{
	struct FEntry
	{
		FHead Head;
		FString Name;
		int32 Universe=1,Start=1,Span=1;
		bool bEditable=false;
		bool operator==(const FEntry&) const = default;
		FRange Range() const { return {Head.IsValid()?Head->GetFName():NAME_None,Name,Universe,Start,Span}; }
	};
	struct FCell
	{
		int32 Row=INDEX_NONE;
		bool bVenue=false,bConflict=false,bPreview=false,bPicked=false;
		FString Label;
	};

	// One hit surface for the 32 x 16 map keeps the patch responsive when a
	// universe changes. Dragging stages a destination and never changes output.
	class SAddressMap final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAddressMap) {} SLATE_END_ARGS()
		FCell Cells[512];
		bool bInvalid=false;
		TFunction<void(int32,bool,bool)> Pick;
		TFunction<bool(int32)> InBatch;
		TFunction<void(int32)> Hover;
		int32 Pressed=0;
		bool bDefer=false;
		void Construct(const FArguments&) { ForceVolatile(true); }
		virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(720,420);}
		static int32 Hit(const FGeometry& G,const FPointerEvent& E)
		{
			const FVector2D P=G.AbsoluteToLocal(E.GetScreenSpacePosition()),Size=G.GetLocalSize();
			if(P.X<0 || P.Y<0 || P.X>=Size.X || P.Y>=Size.Y)return 0;
			return 1+FMath::Clamp(int32(P.X*32/Size.X),0,31)+32*FMath::Clamp(int32(P.Y*16/Size.Y),0,15);
		}
		virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
		{
			if(E.GetEffectingButton()!=EKeys::LeftMouseButton)return FReply::Unhandled();
			Pressed=Hit(G,E);
			const bool bMulti=E.IsShiftDown() || E.IsControlDown();
			// A drag starting on any selected member moves the whole selection.
			// A click without a drag still isolates the clicked fixture.
			bDefer=Pressed && !bMulti && InBatch && InBatch(Pressed);
			if(Pressed && !bDefer && Pick)Pick(Pressed,bMulti,false);
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
		virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
		{
			const int32 N=Hit(G,E);
			if(Hover)Hover(N);
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& E) override
		{
			if(!HasMouseCapture() || E.GetEffectingButton()!=EKeys::LeftMouseButton)return FReply::Unhandled();
			const int32 N=Hit(G,E);
			if(N && Pressed && N!=Pressed && Pick)Pick(N,false,true);
			else if(N && bDefer && Pick)Pick(N,false,false);
			Pressed=0;
			return FReply::Handled().ReleaseMouseCapture();
		}
		virtual void OnMouseLeave(const FPointerEvent& E) override
		{
			SLeafWidget::OnMouseLeave(E);
			if(Hover)Hover(0);
		}
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,
			int32 Layer,const FWidgetStyle&,bool) const override
		{
			const float W=G.GetLocalSize().X/32,H=G.GetLocalSize().Y/16;
			if(W<5 || H<5)return Layer;
			const int32 Pt=FMath::Clamp(int32(FMath::Min(W*.34f,H*.38f)),6,11);
			const auto NumericFont=Font(Pt),NameFont=Font(FMath::Max(6,Pt-1));
			auto Fill=[&](float X,float Y,float Width,float Height,FLinearColor Tint,int32 Z)
			{
				FSlateDrawElement::MakeBox(Out,Layer+Z,G.ToPaintGeometry(FVector2f(Width,Height),FSlateLayoutTransform(FVector2f(X,Y))),
					Solid(),ESlateDrawEffect::None,Tint);
			};
			for(int32 I=0;I<512;++I)
			{
				const FCell& C=Cells[I];
				const bool bUsed=C.bVenue || C.Row!=INDEX_NONE;
				const FLinearColor Tone=C.bConflict?FLinearColor(1,.19f,.18f):C.bVenue?Amber:C.bPicked?Mint:
					(bUsed?Palette[C.Row%UE_ARRAY_COUNT(Palette)]:Muted);
				const float X=(I%32)*W,Y=(I/32)*H;
				const FLinearColor Mark=bInvalid?Amber:Mint;
				Fill(X+.5f,Y+1,W-1,H-2,FMath::Lerp(Ink,C.bPreview?Mark:Tone,C.bPreview?.35f:C.bPicked?.27f:bUsed?.155f:.045f),0);
				const auto Number=FString::FromInt(I+1);
				FSlateDrawElement::MakeText(Out,Layer+2,G.ToPaintGeometry(FVector2f(W,H),
					FSlateLayoutTransform(FVector2f(X+(W-Number.Len()*Pt*.78f)*.5f,Y+(H>29?1.f:(H-Pt*1.6f)*.5f)))),
					Number,NumericFont,ESlateDrawEffect::None,bUsed || C.bPreview?White:Muted);
				if(bUsed)Fill(X,Y+H-3,W,2,Tone,1);
				if(C.bPreview)
				{
					Fill(X,Y+1,W,2,Mark,1);
					if(I%32==0 || !Cells[I-1].bPreview)Fill(X,Y+1,2,H-2,Mark,1);
					if(I%32==31 || !Cells[I+1].bPreview)Fill(X+W-2,Y+1,2,H-2,Mark,1);
				}
				if(!C.Label.IsEmpty() && H>29)
				{
					int32 N=1;
					while((I+N)%32!=0 && Cells[I+N].Row==C.Row)++N;
					const int32 MaxChars=int32((W*N-7)/(Pt*.94f));
					if(MaxChars>=3)
						FSlateDrawElement::MakeText(Out,Layer+3,G.ToPaintGeometry(FVector2f(W*N,16),
							FSlateLayoutTransform(FVector2f(X+3,Y+H-Pt*1.4f-3))),
							C.Label.Left(MaxChars),NameFont,ESlateDrawEffect::None,Tone);
				}
			}
			return Layer+3;
		}
	};

	class SEditor final : public SCompoundWidget
	{
		TWeakObjectPtr<UTSAVMainWidget> Main;
		TWeakObjectPtr<UTSAVDMXFixtureCatalog> Profiles;
		TSharedPtr<SAddressMap> Map;
		TSharedPtr<SVerticalBox> Rows;
		TSharedPtr<SScrollBox> Scroll;
		TSharedPtr<SEditableTextBox> Search;
		TArray<FEntry> Fixtures;
		TArray<FHead> Selected;
		FName Adding;
		TArray<FRange> Plan;
		FString Query,Preview,Status,HoverText,Counts;
		int32 Universe=1,Address=1,VisibleProfiles=100,ReserveEnd=1;
		bool bNew=false,bChanged=false;
		float Elapsed=0;

		UWorld* Scene() const {return Main.IsValid()?Main->GetWorld():nullptr;}
		const FProfile* Definition() const {return Profiles.IsValid() && !Adding.IsNone()?Profiles->FindFixture(Adding):nullptr;}
		const FEntry* Find(FHead Head) const {return Fixtures.FindByPredicate([Head](const FEntry& F){return F.Head==Head;});}
		bool IsLive() const
		{
			const auto* Output=Scene()?Scene()->GetSubsystem<UTSAVArtNetOutput>():nullptr;
			return Output && Output->Sending();
		}

		void Refresh(bool bForce=false)
		{
			if(!Scene() || !Map)return;
			TArray<FEntry> Snapshot;
			for(TActorIterator<ATSAVDMXFixture> It(Scene());It;++It)
			{
				const auto* P=It->GetFixturePatch();
				if(!P)continue;
				const auto* Meta=It->FindComponentByClass<UTSAVSceneObjectComponent>();
				const FString Name=Meta && !Meta->DisplayName.IsEmpty()?Meta->DisplayName.ToString():It->GetName();
				Snapshot.Add({FHead(*It),Name,P->GetUniverseID(),P->GetStartingChannel(),P->GetChannelSpan(),UTSAVLightPanel::CanControl(*It)});
			}
			Snapshot.Sort([](const FEntry& A,const FEntry& B)
			{
				if(A.Universe!=B.Universe)return A.Universe<B.Universe;
				if(A.Start!=B.Start)return A.Start<B.Start;
				return A.Name<B.Name;
			});
			if(!bForce && Snapshot==Fixtures)return;
			Fixtures=MoveTemp(Snapshot);
			if(Selected.ContainsByPredicate([this](FHead H){return !H.IsValid() || !Find(H) || !Find(H)->bEditable;}))
				Selected.Reset();
			HoverText.Reset();
			RebuildList();
			Update();
		}
		virtual void Tick(const FGeometry& G,double Now,float Delta) override
		{
			SCompoundWidget::Tick(G,Now,Delta);
			Elapsed+=Delta;
			if(Elapsed>.35f){Elapsed=0;Refresh();}
		}

		void Update()
		{
			Plan.Reset();
			Status.Reset();
			bChanged=false;
			TArray<FRange> Occupied,Pending;
			for(auto& C:Map->Cells)C={};
			int32 Used=0,Conflicts=0;
			FTSAVVenuePatch::Append(Scene(),Occupied);
			for (const auto& R:Occupied) if(R.Universe==Universe)
				for(int32 N=R.Address;N<R.Address+R.Span;++N)
				{
					auto& Cell=Map->Cells[N-1];
					Cell.bVenue=true;
					if(N==R.Address || N%32==1) Cell.Label=TEXT("House");
					++Used;
				}
			for(int32 I=0;I<Fixtures.Num();++I)
			{
				const auto& F=Fixtures[I];
				Occupied.Add(F.Range());
				if(F.Universe!=Universe)continue;
				for(int32 N=FMath::Max(F.Start,1);N<=FMath::Min(512,F.Start+F.Span-1);++N)
				{
					auto& C=Map->Cells[N-1];
					if(C.Row==INDEX_NONE && !C.bVenue)++Used;
					else if(!C.bConflict){C.bConflict=true;++Conflicts;}
					C.Row=I;
					C.bPicked=Selected.Contains(F.Head);
					if(N==F.Start || N%32==1)C.Label=F.Name;
				}
			}
			Counts=FString::Printf(TEXT("%d used   /   %d free"),Used,512-Used);
			if(Conflicts)Counts+=FString::Printf(TEXT("   /   %d overlaps"),Conflicts);
			if(const auto* D=Definition())
				Pending.Add({TEXT("NewPatchFixture"),D->DisplayName.ToString(),1,1,D->ChannelSpan});
			else for(const auto& H:Selected)if(const auto* F=Find(H))Pending.Add(F->Range());
			Map->bInvalid=false;
			if(Pending.IsEmpty())
			{
				Preview=bNew?TEXT("Choose a fixture profile and an empty start address."):TEXT("Pick a fixture on the map or in the list. Shift-click to add to the move.");
				Map->Cells[Address-1].bPreview=true;
				return;
			}
			FString Error;
			if(!TSAVDMXPatchPlan::Build(Pending,Occupied,Universe,Address,Plan,Error))
			{
				Preview=Error;
				Map->bInvalid=true;
				for(int32 J=Address;J<=FMath::Min(512,Address+Pending[0].Span-1);++J)Map->Cells[J-1].bPreview=true;
				return;
			}
			for(int32 I=0;I<Plan.Num();++I)
			{
				const auto& R=Plan[I];
				bChanged|=bNew || R.Universe!=Pending[I].Universe || R.Address!=Pending[I].Address;
				if(R.Universe==Universe && (bNew || bChanged))
					for(int32 N=R.Address;N<R.Address+R.Span;++N)Map->Cells[N-1].bPreview=true;
			}
			const auto& End=Plan.Last();
			const FString Subject=Plan.Num()==1?Plan[0].Label:FString::Printf(TEXT("%d fixtures in selection order"),Plan.Num());
			Preview=FString::Printf(TEXT("%s    /    U%d.%03d  -  U%d.%03d"),*Subject,Universe,Address,End.Universe,End.Address+End.Span-1);
			if(!bChanged)Preview+=TEXT("    /    Choose a new start or drag to a free slot.");
		}

		void Position(int32 U,int32 N)
		{
			Universe=FMath::Clamp(U,1,63999);
			Address=FMath::Clamp(N,1,512);
			Update();
		}
		void Pick(int32 Index,bool bExtend)
		{
			if(!Fixtures.IsValidIndex(Index))return;
			const auto F=Fixtures[Index];
			if(!F.bEditable){Status=TEXT("Unlock and show this fixture in the room before moving it.");return;}
			if(!bExtend)Selected.Reset();
			if(bExtend && Selected.Contains(F.Head))Selected.Remove(F.Head);
			else Selected.Add(F.Head);
			const auto* First=Selected.IsEmpty()?nullptr:Find(Selected[0]);
			Position(First?First->Universe:F.Universe,First?First->Start:F.Start);
		}
		void HouseRange(bool bRemove)
		{
			if(!Scene() || IsLive())return;
			auto* Project=Scene()->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
			if(!Project)return;
			auto& Venue=Project->Venue;
			if (bRemove)
			{
				if(!Venue.Blocks.RemoveAll([this](const FIntVector& B){return Universe==B.X && Address>=B.Y && Address<=B.Z;}))
				{Status=TEXT("Select an amber address to release that venue range.");return;}
			}
			else
			{
				if(ReserveEnd<Address || ReserveEnd>512){Status=TEXT("Choose an end address at or above Start.");return;}
				for(int32 N=Address;N<=ReserveEnd;++N)
					if(Map->Cells[N-1].bVenue || Map->Cells[N-1].Row!=INDEX_NONE)
					{Status=TEXT("Select an unused range. Move any fixtures first.");return;}
				if(Venue.Blocks.Num()>=4096){Status=TEXT("Venue range limit reached.");return;}
				Venue.Blocks.Emplace(Universe,Address,ReserveEnd);
			}
			Project->MarkDirty();
			Update();
			Status=bRemove?TEXT("Venue range released."):TEXT("Venue range reserved. Amber addresses are excluded from patching.");
		}
		void NextFree()
		{
			Refresh();
			TArray<int32> Spans;
			if(const auto* D=Definition())Spans.Add(D->ChannelSpan);
			else for(auto H:Selected)if(const auto* F=Find(H))Spans.Add(F->Span);
			if(Spans.IsEmpty())Spans.Add(1);
			if(Spans.ContainsByPredicate([](int32 Span){return Span<1 || Span>512;}))
			{
				Status=TEXT("Choose a fixture mode with a valid footprint.");
				return;
			}
			// Search the sorted, half-open occupied intervals. No light may
			// straddle a universe. A later light can roll over even when the
			// first still fits, so a single summed footprint is insufficient.
			TArray<FIntPoint> Used;
			for(const auto& F:Fixtures)if(F.Universe>=1 && F.Universe<=63999 && F.Start>=1 && F.Start<=512)
			{
				const int32 First=(F.Universe-1)*512+F.Start-1;
				Used.Emplace(First,First+FMath::Clamp(F.Span,1,512));
			}
			FTSAVVenuePatch::Reserve(Scene(),Used);
			Used.Sort([](FIntPoint A,FIntPoint B){return A.X<B.X;});
			constexpr int32 Limit=63999*512;
			int32 Start=(Universe-1)*512+Address-1,FirstBlock=0;
			while(Start<Limit)
			{
				if(Start%512+Spans[0]>512)Start+=512-Start%512;
				while(Used.IsValidIndex(FirstBlock) && Used[FirstBlock].Y<=Start)++FirstBlock;
				int32 Cursor=Start,Block=FirstBlock;
				bool bFits=true;
				for(int32 Span:Spans)
				{
					if(Cursor%512+Span>512)Cursor+=512-Cursor%512;
					if(Cursor+Span>Limit){Start=Limit;bFits=false;break;}
					while(Used.IsValidIndex(Block) && Used[Block].Y<=Cursor)++Block;
					if(Used.IsValidIndex(Block) && Cursor+Span>Used[Block].X)
					{
						Start=Cursor==Start?Used[Block].Y:Start+1;
						bFits=false;
						break;
					}
					Cursor+=Span;
				}
				if(bFits){Position(1+Start/512,1+Start%512);return;}
			}
			Status=TEXT("No available range. Choose an earlier universe.");
		}

		bool Apply()
		{
			// Never trust a stale preview. Another window may have repatched,
			// locked or deleted a fixture between frames.
			Refresh();
			Update();
			if(IsLive() || Plan.IsEmpty() || !bChanged || !Main.IsValid())return false;
			auto* History=Main->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
			if(!History)return false;
			const bool bAdding=bNew;
			const FString Done=Preview;
			if(bNew)
			{
				const auto* D=Definition();
				if(!D || !Place)return false;
				auto* NewHead=Place(*D,Status,Universe,Address);
				if(!NewHead)return false;
				bNew=false;
				Adding=NAME_None;
				Selected={FHead(NewHead)};
				Search->SetText(FText::GetEmpty());
			}
			else
			{
				TArray<AActor*> Actors;
				TArray<FString> Before;
				for(auto H:Selected)
				{
					if(!H.IsValid() || !UTSAVLightPanel::CanControl(H.Get()))return false;
					Actors.Add(H.Get());
					Before.Add(H->CaptureTSAVState());
				}
				if(Plan.Num()!=Actors.Num())return false;
				bool bOK=true;
				for(int32 I=0;I<Actors.Num() && bOK;++I)
					bOK=Selected[I]->SetIndividualPatchAddress(Plan[I].Universe,Plan[I].Address);
				if(!bOK || !History->CommitAppliedActorStates(Actors,Before,Txt(TEXT("Move DMX patch"))))
				{
					for(int32 I=0;I<Actors.Num();++I)Selected[I]->RestoreTSAVState(Before[I]);
					Status=TEXT("Move rejected. The original addresses were restored.");
					return false;
				}
			}
			Refresh(true);
			Status=(bAdding?TEXT("Added   "):TEXT("Moved   "))+Done;
			return true;
		}

		void Browse(bool bAdd)
		{
			if(bAdd==bNew)return;
			bNew=bAdd;
			Adding=NAME_None;
			Selected.Reset();
			Search->SetText(FText::GetEmpty());
			RebuildList();
			Update();
		}
		void RebuildList(bool bTop=true)
		{
			Rows->ClearChildren();
			if(bTop){Scroll->ScrollToStart();VisibleProfiles=100;}
			TArray<FString> Terms;
			Query.ParseIntoArrayWS(Terms);
			auto Matches=[&](const FString& S){return !Terms.ContainsByPredicate([&](const FString& Term){return !S.Contains(Term);});};
			auto Row=[this](const FString& Name,const FString& Line,FLinearColor Tone,TFunction<bool()> Chosen,TFunction<void()> Run)
			{
				Rows->AddSlot().AutoHeight().Padding(0,0,4,4)
				[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).HAlign(HAlign_Fill).ContentPadding(FMargin(7,6))
					.ToolTipText(Txt(Name+TEXT("\n")+Line))
					.ButtonColorAndOpacity_Lambda([Chosen]{return FSlateColor(Chosen()?Active:Panel);})
					.OnClicked_Lambda([Run]{Run();return FReply::Handled();})
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().Padding(0,0,7,0)[SNew(SBox).WidthOverride(4)
						[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Tone)]]
					+SHorizontalBox::Slot().FillWidth(1)[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight()[Label(Name)]
						+SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)[Label(Line,Muted,9)]]]];
			};
			if(bNew && Profiles.IsValid())
			{
				int32 N=0;
				for(const auto& D:Profiles->Fixtures)
				{
					if(!D.IsLightOption() || D.ChannelSpan<1 || D.ChannelSpan>512)continue;
					const FString Name=D.Manufacturer.ToString()+TEXT(" ")+D.DisplayName.ToString();
					const FString Issue=TSAVArtChannels::CatalogWarning(D);
					const FString Mode=FString::Printf(TEXT("%d ch   /   %s%s"),D.ChannelSpan,
						Issue.IsEmpty()?TEXT(""):TEXT("Preview only   /   "),*D.GDTFModeName)
						+ (Issue.IsEmpty()?FString():TEXT("   /   ")+Issue);
					if(!Matches(Name+TEXT(" ")+Mode+TEXT(" ")+D.DefinitionId.ToString()))continue;
					if(++N>VisibleProfiles)continue;
					Row(Name,Mode,Issue.IsEmpty()?Mint:Amber,[this,Id=D.DefinitionId]{return Id==Adding;},
						[this,Id=D.DefinitionId]{Adding=Id;Update();});
				}
				if(N>VisibleProfiles)Rows->AddSlot().AutoHeight()[Action(
					FString::Printf(TEXT("Show more   /   %d of %d"),VisibleProfiles,N),[this]{VisibleProfiles+=100;RebuildList(false);})];
			}
			else if(!bNew)for(int32 I=0;I<Fixtures.Num();++I)
			{
				const auto& F=Fixtures[I];
				FString Line=FString::Printf(TEXT("U%d.%03d-%03d   /   %d ch%s"),F.Universe,F.Start,F.Start+F.Span-1,F.Span,
					F.bEditable?TEXT(""):TEXT("   /   Read only"));
				const auto* Def=Profiles.IsValid() && F.Head.IsValid()?Profiles->FindFixture(F.Head->FixtureDefinitionId):nullptr;
				const FString Issue=Def?TSAVArtChannels::PreviewReason(*Def,*F.Head.Get()):FString(TEXT("Unverified profile"));
				if (!Issue.IsEmpty()) Line+=TEXT("   /   Preview only   /   ")+Issue;
				if(!Matches(F.Name+TEXT(" ")+Line))continue;
				Row(F.Name,Line,Issue.IsEmpty()?Palette[I%UE_ARRAY_COUNT(Palette)]:Amber,[this,H=F.Head]{return Selected.Contains(H);},[this,I]
				{
					const auto Mods=FSlateApplication::Get().GetModifierKeys();
					Pick(I,Mods.IsShiftDown() || Mods.IsControlDown());
				});
			}
			if(!Rows->GetChildren()->Num())Rows->AddSlot().AutoHeight()[Label(!bNew && Fixtures.IsEmpty()?
				TEXT("Choose New light to begin."):TEXT("No matching fixtures."),Muted)];
		}

	public:
		SLATE_BEGIN_ARGS(SEditor) {} SLATE_END_ARGS()
		TFunction<ATSAVDMXFixture*(const FProfile&,FString&,int32,int32)> Place;
		void UseSelection(const TArray<TWeakObjectPtr<AActor>>& Targets)
		{
			Refresh();
			TArray<FHead> Next;
			for(auto Actor:Targets)
			{
				FHead H=Cast<ATSAVDMXFixture>(Actor.Get());
				if(const auto* F=Find(H);F && F->bEditable)Next.AddUnique(H);
			}
			if(Next.IsEmpty())return;
			Browse(false);
			Selected=MoveTemp(Next);
			const auto& First=*Find(Selected[0]);
			Position(First.Universe,First.Start);
		}

		void Construct(const FArguments&,TWeakObjectPtr<UTSAVMainWidget> Owner,UTSAVDMXFixtureCatalog* Catalog,
			TWeakObjectPtr<UTSAVLightPatchWidget> Tool)
		{
			Main=Owner;
			Profiles=Catalog;
			auto Numeric=[this](bool bUniverse)
			{
				return SNew(SBox).WidthOverride(bUniverse?75.f:60.f)
					[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<int32>>()).MinValue(1).MaxValue(bUniverse?63999:512).Font(Font(11))
						.Value_Lambda([this,bUniverse]{return bUniverse?Universe:Address;})
						.OnValueCommitted_Lambda([this,bUniverse](int32 V,ETextCommit::Type)
						{Position(bUniverse?V:Universe,bUniverse?Address:V);})];
			};
			ChildSlot[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Ink).Padding(14)
				[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,16,0)[Label(TEXT("DMX patch"),White,17)]
					+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Light console"),[Owner]
						{if(Owner.IsValid())Owner->LightingAction(ETSAVMenuAction::OpenLightConsole);})]
					+SHorizontalBox::Slot().AutoWidth().Padding(5,0)[TSAVLightingMenu::Button(Owner)]
					+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Export CSV"),[Owner]
						{if(Owner.IsValid())Owner->LightingAction(ETSAVMenuAction::ExportLightPatch);})]
					+SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(8,0)
						[SNew(STextBlock).Font(Font()).ColorAndOpacity(Mint).Text_Lambda([this]{return Txt(Counts);})]
					+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Close"),[Tool]{if(Tool.IsValid())Tool->RemoveFromParent();})]]
				+SVerticalBox::Slot().FillHeight(1)
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(.235f).Padding(0,0,12,0)
						[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
							+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("In room"),[this]{Browse(false);},[this]{return !bNew;})]
							+SHorizontalBox::Slot().FillWidth(1.1f).Padding(4,0,0,0)[Action(TEXT("+ New light"),[this]{Browse(true);},[this]{return bNew;})]]
						+SVerticalBox::Slot().AutoHeight().Padding(0,7)
							[SAssignNew(Search,SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(7,8)).Font(Font(10,false)).HintText(Txt(TEXT("Search fixtures or modes")))
								.OnTextChanged_Lambda([this](const FText& S){Query=S.ToString();if(Rows)RebuildList();})]
						+SVerticalBox::Slot().FillHeight(1)[SAssignNew(Scroll,SScrollBox)+SScrollBox::Slot()[SAssignNew(Rows,SVerticalBox)]]
						+SVerticalBox::Slot().AutoHeight().Padding(0,7,0,0)
							[SNew(SBox).IsEnabled_Lambda([this]{return !Selected.IsEmpty();})
							[Action(TEXT("Select in room"),[this]
							{
								auto* LP=Main.IsValid()?Main->GetOwningLocalPlayer():nullptr;
								if(!LP)return;
								TArray<AActor*> Actors;
								for(auto H:Selected)if(H.IsValid())Actors.Add(H.Get());
								if(!Actors.IsEmpty())LP->GetSubsystem<UTSAVSelectionSubsystem>()->ReplaceSelection(Actors);
							})]]]
					+SHorizontalBox::Slot().FillWidth(.765f)
						[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight()
							[SNew(SHorizontalBox)
							+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Label(TEXT("Universe"),Muted)]
							+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("<"),[this]{Position(Universe-1,Address);})]
							+SHorizontalBox::Slot().AutoWidth().Padding(3,0)[Numeric(true)]
							+SHorizontalBox::Slot().AutoWidth()[Action(TEXT(">"),[this]{Position(Universe+1,Address);})]
							+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(16,0,7,0)[Label(TEXT("Start"),Muted)]
							+SHorizontalBox::Slot().AutoWidth()[Numeric(false)]
							+SHorizontalBox::Slot().AutoWidth().Padding(6,0)[Action(TEXT("Next free"),[this]{NextFree();})]
							+SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Right)
								[SNew(SBox).IsEnabled_Lambda([this]{return bChanged && !Plan.IsEmpty() && !IsLive();})
								[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(14,8))
									.ButtonColorAndOpacity(Mint).OnClicked_Lambda([this]{Apply();return FReply::Handled();})
									[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Ink).Text_Lambda([this]
										{return Txt(bNew?TEXT("Add & patch"):TEXT("Move patch"));})]]]]
						+SVerticalBox::Slot().AutoHeight().Padding(0,9)
							[SNew(STextBlock).Font(Font()).AutoWrapText(true)
								.ColorAndOpacity_Lambda([this]{return FSlateColor(Map && Map->bInvalid?Amber:White);})
								.Text_Lambda([this]{return Txt(Preview);})]
						+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(TEXT("Venue / Start through"),Muted)]
					+SHorizontalBox::Slot().AutoWidth().Padding(6,0)[SNew(SBox).WidthOverride(72)
						[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).MinValue(1).MaxValue(512)
						.Value_Lambda([this]{return ReserveEnd;}).OnValueCommitted_Lambda([this](int32 V,ETextCommit::Type){ReserveEnd=V;})]]
					+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Reserve"),[this]{HouseRange(false);})]
					+SHorizontalBox::Slot().AutoWidth().Padding(6,0)[Action(TEXT("Release selected range"),[this]{HouseRange(true);})]]
					+SVerticalBox::Slot().FillHeight(1)[SAssignNew(Map,SAddressMap)]
						+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,3)
							[SNew(STextBlock).Font(Font(10,false)).AutoWrapText(true).ColorAndOpacity(Muted)
								.Text_Lambda([this]{return Txt(!HoverText.IsEmpty()?HoverText:
									bNew?TEXT("The new light starts in front of the 3D camera. Select in room to position it."):
									TEXT("Click an empty address to preview. Move patch confirms the new addresses. Save the project to keep them."));})]]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)
					[SNew(STextBlock).Font(Font()).AutoWrapText(true).ColorAndOpacity(Amber)
						.Text_Lambda([this]{return Txt(IsLive()?TEXT("Stop Art-Net output before editing addresses."):Status);})]]];
			Map->InBatch=[this](int32 N){return Selected.Num()>1 && Map->Cells[N-1].bPicked;};
			Map->Pick=[this](int32 N,bool bMulti,bool bDrop)
			{
				const int32 I=Map->Cells[N-1].Row;
				if(bNew || bDrop || I==INDEX_NONE)Position(Universe,N);
				else Pick(I,bMulti);
			};
			Map->Hover=[this](int32 N)
			{
				if(!N){HoverText.Reset();return;}
				const int32 I=Map->Cells[N-1].Row;
				HoverText=FString::Printf(TEXT("U%d.%03d   /   "),Universe,N);
				if(Fixtures.IsValidIndex(I))
				{
					const auto& F=Fixtures[I];
					HoverText+=FString::Printf(TEXT("%s   /   %03d-%03d   /   %d channels"),*F.Name,F.Start,F.Start+F.Span-1,F.Span);
				}
				else if(Map->Cells[N-1].bVenue)
			{
				if(auto* Venue=FTSAVVenuePatch::For(Scene()))for(const auto& B:Venue->Blocks)
					if(B.X==Universe && N>=B.Y && N<=B.Z) HoverText+=FString::Printf(TEXT("Venue reservation %d-%d"),B.Y,B.Z);
			}
			else HoverText+=TEXT("Free");
			};
			Refresh(true);
		}
#if !UE_BUILD_SHIPPING
		bool Review()
		{
			auto Fail=[this](const TCHAR* Stage)
			{
				UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_LIGHT_PATCH_FAIL %s U%d.%03d selection=%d placed=%d planned=%d new=%d profile=%s preview=%s feedback=%s"),
					Stage,Universe,Address,Selected.Num(),Fixtures.Num(),Plan.Num(),int32(bNew),*Adding.ToString(),*Preview,*Status);
				return false;
			};
			if(!Profiles.IsValid() || !Main.IsValid())return Fail(TEXT("Catalog or main widget"));
			auto* History=Main->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
			if(!History)return Fail(TEXT("No history"));
			// Drive the same profile, collision check, address map and commands as a real patch.
			TArray<FName> Models;
			for(const auto& D:Profiles->Fixtures)
				if(D.IsLightOption() && !D.bReviewPatch && D.ChannelSpan>=20 && D.ChannelSpan<=48)
				{
					Models.Add(D.DefinitionId);
					if(Models.Num()==6)break;
				}
			if(Models.Num()<2)return Fail(TEXT("Catalog profiles"));
			Position(2,101);
			ReserveEnd=120;
			HouseRange(false);
			int32 FreeU=2,FreeA=95;
			if(!Map->Cells[119].bVenue || !FTSAVVenuePatch::Skip(Scene(),16,FreeU,FreeA) || FreeA!=121)
				return Fail(TEXT("Venue skip"));
			TArray<FRange> House,Check;
			FTSAVVenuePatch::Append(Scene(),House);
			FString Problem;
			if(TSAVDMXPatchPlan::Build({{TEXT("Test"),TEXT("Test"),2,95,16}},House,2,95,Check,Problem) ||
				!Problem.Contains(TEXT("venue reservation")))return Fail(TEXT("Venue overlap"));
			HouseRange(true);
			if(Map->Cells[119].bVenue)return Fail(TEXT("Venue release"));
			UE_LOG(LogTemp,Display,TEXT("TSAV_VENUE_DMX_PASS"));
			const int32 Initial=Fixtures.Num();
			for(int32 I=0;I<8;++I)
			{
				Browse(true);
				Adding=Models[I%Models.Num()];
				Position(1,1);
				if(I && (!Plan.IsEmpty() || Apply()))return Fail(TEXT("Collision accepted"));
				NextFree();
				if(!Apply())return Fail(TEXT("New fixture"));
				if(Fixtures.Num()!=Initial+I+1 || Selected.Num()!=1)return Fail(TEXT("New fixture roster"));
				UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PATCH_ADDED U%d.%03d span=%d"),Universe,Address,Fixtures.Last().Span);
			}
			Position(1,512);
			if(!Plan.IsEmpty() || Apply())return Fail(TEXT("Overflow accepted"));
			const int32 FirstSpan=Fixtures[0].Span,LastSpan=Fixtures.Last().Span;
			Pick(Fixtures.Num()-1,false);
			Position(2,FirstSpan+1);
			if(!Apply())return Fail(TEXT("Single move"));
			Pick(0,false);Pick(1,true);Pick(1,true);
			if(Selected.Num()!=1)return Fail(TEXT("Remove from selection"));
			Pick(1,true);
			if(Selected.Num()!=2)return Fail(TEXT("Add to selection"));
			Position(2,1);
			if(!Plan.IsEmpty())return Fail(TEXT("Batch collision accepted"));
			NextFree();
			if(Plan.Num()!=2 || Universe!=2 || Address!=FirstSpan+LastSpan+1)return Fail(TEXT("Batch next free"));
			if(!History->Undo())return Fail(TEXT("Undo single move"));
			Refresh(true);
			if(Selected.Num()!=2)return Fail(TEXT("Selection lost after undo"));
			const auto Moving=Selected;
			const int32 Span=Moving[0]->GetFixturePatch()->GetChannelSpan();
			Position(2,513-Span);
			if(!Apply())return Fail(TEXT("Batch apply"));
			if(Moving[0]->GetFixturePatch()->GetUniverseID()!=2 || Moving[1]->GetFixturePatch()->GetUniverseID()!=3 ||
				Moving[1]->GetFixturePatch()->GetStartingChannel()!=1)return Fail(TEXT("Batch rollover"));
			if(!History->Undo() || Moving[0]->GetFixturePatch()->GetUniverseID()!=1)return Fail(TEXT("Batch undo"));
			if(!History->Redo() || Moving[1]->GetFixturePatch()->GetUniverseID()!=3)return Fail(TEXT("Batch redo"));
			if(!History->Undo())return Fail(TEXT("Batch reset"));
			Refresh(true);
			// Undo restores addresses without changing the universe the operator is viewing.
			Position(1,1);
			Map->Pick(1,false,false);
			if(Selected.Num()!=1 || Selected[0]!=Moving[0])return Fail(TEXT("Map source"));
			Map->Pick(401,false,true);
			if(!bChanged || Plan.Num()!=1 || Address!=401)return Fail(TEXT("Map destination"));
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_LIGHT_PATCH_PASS new=8 conflict=1 overflow=1 multi=2 nextFreeBatch=1 wrap=1 undo=1 redo=1 map=1"));
			return true;
		}
#endif
	};
}

TSharedRef<SWidget> UTSAVLightPatchWidget::RebuildWidget()
{
	Catalog=Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad());
	SAssignNew(Editor,TSAVPatchUI::SEditor,Host,Catalog.Get(),TWeakObjectPtr<UTSAVLightPatchWidget>(this));
	Editor->Place=[Owner=Host](const FTSAVDMXFixtureDefinition& Definition,FString& Error,int32 U,int32 A)
	{
		return Owner.IsValid()?Owner->PlaceFixture(Definition,Error,U,A):nullptr;
	};
	return Editor.ToSharedRef();
}

void UTSAVLightPatchWidget::UseConsoleSelection()
{
	if(!Editor || !Host.IsValid())return;
	auto* Desk=Host->LightDesk.Get();
	if(Desk && (Desk->GetParent() || Desk->IsInViewport()))Editor->UseSelection(Desk->SelectionForPatch());
}

void UTSAVLightPatchWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Editor.Reset();
}

#if !UE_BUILD_SHIPPING
bool UTSAVLightPatchWidget::Review()
{
	if(!Editor)UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_LIGHT_PATCH_FAIL No editor"));
	return Editor && Editor->Review();
}
#endif
