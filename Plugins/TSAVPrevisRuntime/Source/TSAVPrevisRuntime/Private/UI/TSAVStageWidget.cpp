// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVStageWidget.h"
#include "UI/TSAVCalculation.h"
#include "Core/TSAVUnits.h"

#include "TSAVDialogStyle.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVStagePanel
{
	using FPlan=FTSAVStagePlan;
	const FLinearColor Ink(.011f,.021f,.038f), Card(.026f,.045f,.074f), Key(.12f,.86f,.74f);
	const FLinearColor Muted(.55f,.68f,.79f), Selected(.008f,.22f,.22f), Control(.055f,.09f,.135f);
	const FLinearColor Alert(1.f,.60f,.26f);
	static const FSlateBrush* Fill() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }
	static FSlateFontInfo Font(int32 Size,bool bBold=false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold?"Bold":"Regular",Size);
	}
	static TSharedRef<STextBlock> Label(const FString& Caption, int32 Size=11, FLinearColor Color=Muted, bool bBold=false)
	{
		return SNew(STextBlock).Text(FText::FromString(Caption)).Font(Font(Size,bBold)).ColorAndOpacity(Color).AutoWrapText(true);
	}
	static TSharedRef<SWidget> Button(const FString& Caption,TFunction<void()> Action,TFunction<bool()> Active={}, TFunction<FString()> Live={})
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(7,7)).HAlign(HAlign_Center)
			.ButtonColorAndOpacity_Lambda([Active]{return Active && Active()?Selected:Control;})
			.OnClicked_Lambda([Action]{Action(); return FReply::Handled();})
			[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(FLinearColor::White).AutoWrapText(true)
				.Text_Lambda([Caption,Live]{return FText::FromString(Live ? Live() : Caption);})];
	}

	class SFootprint final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFootprint) {} SLATE_END_ARGS()
		void Construct(const FArguments&) {}
		FTSAVStageSpec Spec;
		FPlan Plan;
		FString Error;
		void Update(const FTSAVStageSpec& Value,bool bFeet)
		{
			Spec=Value;
			Plan.Build(Spec,Error,bFeet);
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(240,144); }
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,
			FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool) const override
		{
			if (!Error.IsEmpty() || Plan.Decks.IsEmpty()) return Layer;
			const FVector2f S(G.GetLocalSize());
			const float Side=FPlan::SideReach(Spec), Back=FPlan::RearReach(Spec), Front=FPlan::FrontReach(Spec);
			const float K=FMath::Min((S.X-12)/(Spec.Width+2*Side),(S.Y-12)/(Spec.Depth+Back+Front));
			if (K<=0) return Layer;
			const float CX=S.X*.5f, CY=S.Y*.5f+(Back-Front)*.5f*K;
			auto Rect=[&](float X,float Y,float W,float H,const FLinearColor& Color,int32 Z)
			{
				FSlateDrawElement::MakeBox(Out, Layer+Z, G.ToPaintGeometry(FVector2f(W,H),
					FSlateLayoutTransform(FVector2f(X-W*.5f,Y-H*.5f))),Fill(),ESlateDrawEffect::None,Color);
			};
			for (const auto& Deck:Plan.Decks)
			{
				const float W=K*Deck.Width, D=K*Deck.Depth;
				const float X=CX+K*Deck.Y, Y=CY-K*Deck.X;
				Rect(X,Y,FMath::Max(W-.9f,.5f),FMath::Max(D-.9f,.5f),Selected,1);
				if (FMath::Min(W,D)<10) continue;
				for (int I=0; I<Deck.Legs/2; ++I)
					for (float Sign:{-1.f,1.f})
					{
						const float T=-1.f+I*2.f/(Deck.Legs/2-1);
						Rect(X+(W*.5f-3)*(W>D?T:Sign),Y+(D*.5f-3)*(W>D?Sign:T),1.8f,1.8f,Muted,2);
					}
			}
			auto Edge=[&](const FPlan::FRun& Run, float Offset,float Thickness, FLinearColor Color)
			{
				const bool bLong=Run.Edge==0 || Run.Edge==3;
				const float X=bLong ? Run.Offset*K : (Run.Edge==1?-1.f:1.f)*(Spec.Width*K*.5f+Offset);
				const float Y=bLong ? (Run.Edge==0?1.f:-1.f)*(Spec.Depth*K*.5f+Offset) : -Run.Offset*K;
				Rect(CX+X,CY+Y,bLong?Run.Length*K:Thickness,bLong?Thickness:Run.Length*K,Color,3);
			};
			for (const auto& Run:Plan.Skirts) Edge(Run,0,2.5f,Key);
			const float Tread=FPlan::TreadCm*K;
			for (const auto& Run:Plan.Stairs)
				for (int32 N=0;N<Spec.Steps;++N)
					Edge(Run,(N+.5f)*Tread,FMath::Max(.5f,Tread*.8f),Alert);
			return Layer+3;
		}
	};

	class SStageControls final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SStageControls) {}
			SLATE_ARGUMENT(FTSAVStageSpec*, Data)
			SLATE_ARGUMENT(TFunction<void()>, Changed)
			SLATE_ARGUMENT(TFunction<FVector()>, Dimensions)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Model=Args._Data;
			Notify=Args._Changed;
			Dimensions=Args._Dimensions;
			bFeet=TSAVUnits::Feet();
			auto Fields=SNew(SVerticalBox);
			auto Add=[Fields](TSharedRef<SWidget> Entry,float Top=7)
			{
				Fields->AddSlot().AutoHeight().Padding(0,Top,0,0)[Entry];
			};
			if (!Dimensions)
			{
				Add(Label(TEXT("Stage size"),14,FLinearColor::White,true),0);
				Add(SAssignNew(SizeFields,SHorizontalBox));
				SetUnits(TSAVUnits::Feet());
				auto Presets=SNew(SHorizontalBox);
				for (int Width:{16,24,32,40})
				{
					Presets->AddSlot().FillWidth(1).Padding(0,0,4,0)
						[Button(TEXT(""),[this,Width]
						{
							Model->Width=Width*FPlan::Foot;
							Model->Depth=Model->Width*.5f;
							Refresh();
						},{},[Width]{return FString::Printf(TEXT("%s x %s"),
							*TSAVUnits::Number(TSAVUnits::ToDisplay(Width*FPlan::Foot),2),
							*TSAVUnits::Length(Width*FPlan::Foot*.5,TSAVUnits::Feet()?0:2));})];
				}
				Add(Presets);
			}
			Add(SNew(STextBlock).Font(Font(13,true)).ColorAndOpacity(FLinearColor::White)
				.Text_Lambda([]{return FText::FromString(FString(TEXT("Deck size  /  "))+TSAVUnits::DistanceUnit());}),12);
			auto Decks=SNew(SHorizontalBox);
			for (int32 I=0;I<FPlan::DeckTypes;++I)
			{
				const FVector2D Size=FPlan::DeckSize(I);
				Decks->AddSlot().FillWidth(1).Padding(0,0,4,0)[Button(TEXT(""),
					[this,I]{Model->Deck=I; Refresh();},[this,I]{return Model->Deck==I;},[Size]{
						return TSAVUnits::Number(TSAVUnits::ToDisplay(Size.Y*FPlan::Foot),2)+TEXT(" x ")+
							TSAVUnits::Number(TSAVUnits::ToDisplay(Size.X*FPlan::Foot),2);})];
			}
			Add(Decks);
			Add(SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,12,0)[Toggle(TEXT("Rotate decks"),&Model->bRotate)]
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("The largest deck uses six legs. Smaller decks use four."),10)]);
			Add(Label(TEXT("Skirting"),13,FLinearColor::White,true),12);
			Add(SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1)[Toggle(TEXT("Front"),&Model->bFront)]
				+SHorizontalBox::Slot().FillWidth(1)[Toggle(TEXT("Left"),&Model->bLeft)]
				+SHorizontalBox::Slot().FillWidth(1)[Toggle(TEXT("Right"),&Model->bRight)]
				+SHorizontalBox::Slot().FillWidth(1)[Toggle(TEXT("Rear"),&Model->bBack)]);
			Add(Label(TEXT("Stair units"),13,FLinearColor::White,true),12);
			auto Count=SNew(SHorizontalBox);
			for (int32 I=0;I<=4;++I)
			{
				Count->AddSlot().FillWidth(1).Padding(0,0,4,0)
					[Button(I?FString::FromInt(I):FString(TEXT("None")),[this,I]{ Model->StairCount=I; Refresh(); }, [this,I]{ return Model->StairCount==I; })];
			}
			Add(Count);
			auto Flights=SNew(SVerticalBox).Visibility_Lambda([this]{ return Model->StairCount ? EVisibility::Visible : EVisibility::Collapsed; });
			Flights->AddSlot().AutoHeight()[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,7,0)[Field(TEXT("Steps per unit"),&Model->Steps,1,20)]
				+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,7,0)[SAssignNew(StairWidthField,SBox)]
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Bottom).Padding(0,0,0,3)[Toggle(TEXT("Handrails"), &Model->bRails)]];
			Flights->AddSlot().AutoHeight().Padding(0,8,0,0)[Label(TEXT("Edges are viewed from the audience. Slide each stair unit to position it."),10)];
			Add(Flights);
			Flight(Flights,0,&Model->EdgeA,&Model->PercentA);
			Flight(Flights,1,&Model->EdgeB,&Model->PercentB);
			Flight(Flights,2,&Model->EdgeC,&Model->PercentC);
			Flight(Flights,3,&Model->EdgeD,&Model->PercentD);

			const bool bCompact=!!Dimensions;
			RefreshStairWidth();
			auto Preview=SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(12)[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[Label(TEXT("STAGE PLAN    /    AUDIENCE BELOW"),10,Key,true)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,6)[SNew(SBox).HeightOverride(bCompact?120.f:190.f)[SAssignNew(Plot,SFootprint)]]
				+SVerticalBox::Slot().AutoHeight()[Label(TEXT("Teal edges show skirts. Orange marks the steps."),10)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)[SAssignNew(Summary,STextBlock).AutoWrapText(true).Font(Font(11,true)).ColorAndOpacity(FLinearColor::White)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,4)[SAssignNew(Warning,STextBlock).AutoWrapText(true).Font(Font(10)).ColorAndOpacity(Alert)]
				+SVerticalBox::Slot().AutoHeight()[SAssignNew(PickList,STextBlock).Font(Font(10)).AutoWrapText(true).ColorAndOpacity(Muted)]
			];
			if (bCompact)
			{
				Add(Preview,12);
				ChildSlot[Fields];
			}
			else
			{
				ChildSlot[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(.59f).Padding(0,0,18,0)[SNew(SScrollBox)+SScrollBox::Slot()[Fields]]
					+SHorizontalBox::Slot().FillWidth(.41f)[SNew(SScrollBox)+SScrollBox::Slot()[Preview]]];
			}
			UpdatePlot();
		}

		virtual void Tick(const FGeometry& Geometry,double Time,float Delta) override
		{
			SCompoundWidget::Tick(Geometry,Time,Delta);
			if (bFeet!=TSAVUnits::Feet()) SetUnits(TSAVUnits::Feet());
			if (Dimensions && !LastSize.Equals(Dimensions(),.001)) UpdatePlot();
		}
	private:
		void Refresh()
		{
			if (Notify) Notify();
			UpdatePlot();
		}
		void UpdatePlot()
		{
			FTSAVStageSpec Spec=*Model;
			if (Dimensions)
			{
				LastSize=Dimensions();
				Spec.Width=LastSize.X; Spec.Depth=LastSize.Y; Spec.Height=LastSize.Z;
			}
			const bool bImperial=bFeet;
			Plot->Update(Spec,bImperial);
			const FPlan& Plan=Plot->Plan;
			FString Message=Plot->Error;
			if (Message.IsEmpty() && Plan.CustomDecks)
				Message=FString::Printf(TEXT("%d custom deck(s) fill the remaining space. Choose multiples of the deck size to use standard pieces."),Plan.CustomDecks);
			Warning->SetText(FText::FromString(Message));
			FString List;
			if (Plot->Error.IsEmpty() && !Dimensions)
				for (const auto& Item:Plan.Items) List+=FString::Printf(TEXT("\n%d   %s"),Item.Qty,*Item.Label);
			PickList->SetText(FText::FromString(List));
			if (Plot->Error.IsEmpty())
				Summary->SetText(FText::FromString(FString::Printf(TEXT("%d decks   /   %d legs   /   %.2f %s skirt   /   %d stair units"),
					Plan.Decks.Num(),Plan.Legs,Plan.SkirtCm/(bImperial?FPlan::Foot:100.f),bImperial?TEXT("ft"):TEXT("m"),Plan.Stairs.Num())));
			else Summary->SetText(FText::GetEmpty());
		}
		void RefreshStairWidth()
		{
			const bool bImperial=bFeet;
			StairWidthField->SetContent(Field(bImperial?TEXT("Width (ft)"):TEXT("Width (m)"),
				&Model->StairWidth,50.f,500.f,bImperial?FPlan::Foot:100.f));
		}
		void SetUnits(bool bUseFeet)
		{
			bFeet=bUseFeet;
			if (SizeFields)
			{
				const float Scale=bFeet ? FPlan::Foot : 100.f;
				SizeFields->ClearChildren();
				SizeFields->AddSlot().FillWidth(1).Padding(0,0,6,0)[Field(bFeet?TEXT("Width (ft)"):TEXT("Width (m)"),&Model->Width,60.f,10000.f,Scale)];
				SizeFields->AddSlot().FillWidth(1).Padding(0,0,6,0)[Field(bFeet?TEXT("Depth (ft)"):TEXT("Depth (m)"),&Model->Depth,60.f,10000.f,Scale)];
				SizeFields->AddSlot().FillWidth(1)[Field(bFeet?TEXT("Height (in)"):TEXT("Height (cm)"),&Model->Height,10.f,500.f,bFeet?2.54f:1.f)];
			}
			if (StairWidthField) RefreshStairWidth();
			if (Plot) UpdatePlot();
		}
		template<typename T>
		TSharedRef<SWidget> Field(const FString& Caption,T* Value,T Min,T Max,T Scale=1)
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Label(Caption,10)]
				+SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<T>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<T>>()).MinValue(Min/Scale).MaxValue(Max/Scale)
					.MinFractionalDigits(0).MaxFractionalDigits(4).Value_Lambda([Value,Scale]{return *Value/Scale;})
					.OnValueCommitted_Lambda([this,Value,Min,Max,Scale](T V,ETextCommit::Type)
					{
						*Value=FMath::Clamp<T>(V*Scale,Min,Max);
						Refresh();
					})];
		}
		TSharedRef<SWidget> Toggle(const FString& Caption,bool* Value)
		{
			return SNew(SCheckBox)
				.IsChecked_Lambda([Value]{ return *Value ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this,Value](ECheckBoxState V){ *Value=V==ECheckBoxState::Checked; Refresh(); })
				[Label(Caption,10,FLinearColor::White)];
		}
		void Flight(TSharedRef<SVerticalBox> Box,int32 Index,int32* Edge,float* Percent)
		{
			auto Locations=SNew(SHorizontalBox);
			const TCHAR* Edges[]={TEXT("Front"),TEXT("Left"),TEXT("Right"),TEXT("Rear")};
			for (int I=0; I<4; ++I)
				Locations->AddSlot().FillWidth(1).Padding(0,0,4,0)[Button(Edges[I],
					[this,Edge,I]{ *Edge=I; Refresh(); },[Edge,I]{return *Edge==I;})];
			Box->AddSlot().AutoHeight().Padding(0,8,0,0)
				[SNew(SVerticalBox).Visibility_Lambda([this,Index]{ return Index<Model->StairCount ? EVisibility::Visible:EVisibility::Collapsed; })
				+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,10,0)
						[Label(FString::Printf(TEXT("Stairs %d"),Index+1),10,Key,true)]
					+SHorizontalBox::Slot().FillWidth(1)[Locations]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,10,0)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted)
						.Text_Lambda([Edge]{return FText::FromString(*Edge==0 || *Edge==3 ? TEXT("Left") : TEXT("Front"));})]
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(SSlider)
						.Value_Lambda([Percent]{ return *Percent*.01f; }).SliderHandleColor(Key)
						.OnValueChanged_Lambda([this,Percent](float V){*Percent=FMath::Clamp(V*100.f,0.f,100.f);Refresh();})]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10,0)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted)
						.Text_Lambda([Edge]{return FText::FromString(*Edge==0 || *Edge==3 ? TEXT("Right") : TEXT("Rear"));})]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Button(TEXT("Center"),[this,Percent]{ *Percent=50; Refresh(); })]]];
		}
		FTSAVStageSpec* Model=nullptr;
		TFunction<void()> Notify;
		TFunction<FVector()> Dimensions;
		FVector LastSize=FVector::ZeroVector;
		TSharedPtr<SHorizontalBox> SizeFields;
		TSharedPtr<SBox> StairWidthField;
		TSharedPtr<SFootprint> Plot;
		TSharedPtr<STextBlock> Summary,Warning,PickList;
		bool bFeet=true;
	};

	class SStandalone final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SStandalone) {}
			SLATE_ARGUMENT(UTSAVStageWidget*, Owner)
		SLATE_END_ARGS()
		void Construct(const FArguments& Args)
		{
			Owner=Args._Owner;
			bEdit=Owner->Editing.IsValid();
			if (bEdit) Data=Owner->Editing->GetSpec();
			const bool bScaled=bEdit && !Owner->Editing->GetActorScale3D().Equals(FVector::OneVector,.001);
			ChildSlot[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(FLinearColor(.004f,.009f,.019f,.94f)).Padding(14)
				.HAlign(HAlign_Center).VAlign(VAlign_Center)
				[SNew(SBox).WidthOverride(1040).HeightOverride(724)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Ink).Padding(20)
					[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()[Label(TEXT("Event Production Planner    /    Staging"),11,Key,true)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,16)[Label(bEdit?TEXT("Configure stage"):TEXT("Add a stage"),21,FLinearColor::White,true)]
					+SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility(bScaled?EVisibility::Visible:EVisibility::Collapsed)
						.Padding(0,0,0,10)[Label(TEXT("The 3D view scales this stage separately. Reset X, Y and Z scale to 1 in the inspector so these deck sizes match the scene."),11,Alert,true)]]
					+SVerticalBox::Slot().FillHeight(1)[FTSAVStageUI::Editor(Data,[this]{ Status.Reset(); })]
					+SVerticalBox::Slot().AutoHeight().Padding(0,14,0,0)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,14,0)[SNew(STextBlock)
							.AutoWrapText(true).Font(Font(10)).ColorAndOpacity_Lambda([this]{ return Status.IsEmpty()?Muted:Alert; })
							.Text_Lambda([this]{ return FText::FromString(Status.IsEmpty()?
								FString(TEXT("Height changes carry equipment resting on the deck. Check access and have a qualified staging provider verify the design.")):Status); })]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)[Button(TEXT("Cancel"),[this]{Close();})]
						+SHorizontalBox::Slot().AutoWidth()[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(18,10))
							.ButtonColorAndOpacity(Key).OnClicked_Lambda([this]{ Apply(); return FReply::Handled(); })
							[Label(bEdit?TEXT("Update stage"):TEXT("Add stage"),12,Ink,true)]]]
				]]]];
		}
	private:
		void Close() { if (Owner.IsValid()) Owner->RemoveFromParent(); }
		void Apply()
		{
			if (!Owner.IsValid() || !FPlan::Validate(Data,Status)) return;
			auto* GI=Owner->GetGameInstance();
			auto* Commands=GI ? GI->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;
			if (!Commands || !Owner->GetWorld()) { Status=TEXT("No active event. Reopen the project and try again."); return; }
			ATSAVStage* Actor=Owner->Editing.Get();
			if (bEdit)
			{
				if (!Actor) { Status=TEXT("This stage has been removed."); return; }
				const auto* Identity=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
				if (Identity && Identity->bLocked) { Status=TEXT("Unlock the stage before editing."); return; }
				const FString Before=Actor->CaptureTSAVState();
				if (!Actor->Configure(Data)) { Status=TEXT("Unable to update the stage."); return; }
				Commands->CommitAppliedActorState(Actor,Before,FText::FromString(TEXT("Configure stage")),&Status);
				if (!Status.IsEmpty()) return;
			}
			else
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Actor=Owner->GetWorld()->SpawnActor<ATSAVStage>(Owner->Placement,FRotator::ZeroRotator,Params);
				if (!Actor || !Actor->Configure(Data) || !Commands->CommitSpawnedActor(Actor,FText::FromString(TEXT("Add stage"))))
				{
					if (Actor) Actor->Destroy();
					Status=TEXT("Unable to add stage. Check the stage and stairs against the room bounds.");
					return;
				}
			}
			if (auto* Player=Owner->GetOwningLocalPlayer())
				if (auto* Selection=Player->GetSubsystem<UTSAVSelectionSubsystem>()) Selection->SelectActor(Actor);
			Close();
		}
		TWeakObjectPtr<UTSAVStageWidget> Owner;
		FTSAVStageSpec Data;
		FString Status;
		bool bEdit=false;
	};
}

TSharedRef<SWidget> FTSAVStageUI::Editor(FTSAVStageSpec& Spec,TFunction<void()> OnChange,TFunction<FVector()> GetDimensions)
{
	return SNew(TSAVStagePanel::SStageControls).Data(&Spec).Changed(MoveTemp(OnChange)).Dimensions(MoveTemp(GetDimensions));
}

TSharedRef<SWidget> UTSAVStageWidget::RebuildWidget()
{
	return SNew(TSAVStagePanel::SStandalone).Owner(this);
}
