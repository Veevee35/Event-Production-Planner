// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVFOHWidget.h"
#include "UI/TSAVCalculation.h"
#include "Core/TSAVUnits.h"
#include "Scene/TSAVEventBuilder.h"
#include "TSAVDialogStyle.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVFOH
{
	static const FLinearColor Ink(.011f,.021f,.038f);
	static const FLinearColor Accent(.12f,.86f,.74f);
	static const FLinearColor Muted(.58f,.71f,.80f);
	static const FLinearColor Idle(.06f,.10f,.15f);

	static TSharedRef<STextBlock> Text(const FString& Caption,int Size=11,FLinearColor Color=Muted)
	{
		return SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle(Size>11?"Bold":"Regular",Size))
			.AutoWrapText(true).ColorAndOpacity(Color).Text(FText::FromString(Caption));
	}

	static TSharedRef<SWidget> Button(const FString& Caption,TFunction<void()> Call,bool bHighlight=false)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(12,8))
			.ButtonColorAndOpacity(bHighlight?Accent:Idle)
			.OnClicked_Lambda([Call]{Call();return FReply::Handled();})[Text(Caption,11,bHighlight?Ink:FLinearColor::White)];
	}

	class SDeck final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDeck){} SLATE_ARGUMENT(FTSAVFOHStage*,Spec) SLATE_ARGUMENT(TFunction<void()>,Changed) SLATE_END_ARGS()
		void Construct(const FArguments& Args)
		{
			Data=Args._Spec;
			Changed=Args._Changed;
			auto Sides=SNew(SHorizontalBox);
			const TCHAR* Choices[]={TEXT("None"),TEXT("House left"),TEXT("House right"),TEXT("Both sides"),TEXT("Rear")};
			for (int32 Index=0; Index<UE_ARRAY_COUNT(Choices); ++Index)
			{
				Sides->AddSlot().FillWidth(Index==0 || Index==4 ? .72f : 1.f).Padding(0,0,4,0)
				[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(4,7)).HAlign(HAlign_Center)
					.ButtonColorAndOpacity_Lambda([this,Index]{return Data->StairPlacement==Index ? Accent : Idle;})
					.OnClicked_Lambda([this,Index]{Data->StairPlacement=Index;Changed();return FReply::Handled();})
					[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",10)).Text(FText::FromString(Choices[Index]))
						.ColorAndOpacity_Lambda([this,Index]{return FSlateColor(Data->StairPlacement==Index ? Ink : FLinearColor::White);})]];
			}
			ChildSlot[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,14)
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,10,0)
					[Text(TEXT("FOH tables"),12,FLinearColor::White)]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)
					[SNew(SBox).WidthOverride(85)[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<int32>>()).MinValue(1).MaxValue(FTSAVFOHStage::MaxTables)
						.Value_Lambda([this]{return Data->TableCount;})
						.OnValueCommitted_Lambda([this](int32 Count,ETextCommit::Type)
						{
							if (Count!=Data->TableCount) { Data->SetTableCount(Count); Changed(); }
						})]]
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
					[SNew(STextBlock).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",11)).ColorAndOpacity(Accent)
						.Text_Lambda([this]
						{
							const int32 Decimals=TSAVUnits::Feet() ? 0 : 2;
							if (Data->LegacyTableWidth>0.f)
								return FText::FromString(TEXT("Saved desk  /  ")+TSAVUnits::Length(Data->LegacyTableWidth));
							return FText::FromString(TSAVUnits::Length(FTSAVFOHStage::TableLength,Decimals)+TEXT(" each   /   ")+
								TSAVUnits::Length(Data->TableSpan(),Decimals)+TEXT(" total width"));
						})]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[SNew(SBox).Visibility_Lambda([this]{return Data->LegacyTableWidth>0.f ? EVisibility::Visible : EVisibility::Collapsed;})
						[Button(TEXT("Use 8 ft table"),[this]{Data->SetTableCount(1);Changed();})]]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[SNew(SCheckBox)
					.IsChecked_Lambda([this]{return Data->bEnabled?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
					.OnCheckStateChanged_Lambda([this](ECheckBoxState V){Data->bEnabled=V==ECheckBoxState::Checked;Changed();})
					[Text(TEXT("Raise front of house on a stage"),13,FLinearColor::White)]]
				+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).IsEnabled_Lambda([this]{return Data->bEnabled;})
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Field(TEXT("Width"),&Data->Width)]
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Field(TEXT("Depth"),&Data->Depth)]
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Field(TEXT("Height"),&Data->Height,true)]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,7,0)[Preset(12)]
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,12,0)[Preset(16)]
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,12,0)
						[Button(TEXT("Fit tables"),[this]{Data->Width=Data->TableSpan();Changed();})]
						+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(SCheckBox)
							.IsChecked_Lambda([this]{return Data->bSkirt?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
							.OnCheckStateChanged_Lambda([this](ECheckBoxState V){Data->bSkirt=V==ECheckBoxState::Checked;Changed();})
							[Text(TEXT("Skirt all sides"),11,FLinearColor::White)]]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,3,0,6)[Text(TEXT("FOH stairs"),12,FLinearColor::White)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Sides]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)
					[SNew(SHorizontalBox).Visibility_Lambda([this]{return Data->StairPlacement ? EVisibility::Visible : EVisibility::Collapsed;})
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Field(TEXT("Stair width"),&Data->StairWidth)]
						+SHorizontalBox::Slot().FillWidth(.8f).Padding(0,0,8,0)
						[SNew(SVerticalBox)
							+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[Text(TEXT("Steps"),10)]
							+SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<int32>>()).MinValue(1).MaxValue(20)
								.Value_Lambda([this]{return Data->Treads();})
								.OnValueCommitted_Lambda([this](int32 N,ETextCommit::Type)
								{
									if(N!=Data->Treads()){Data->StairSteps=FMath::Clamp(N,1,20);Changed();}
								})]]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0,0,14,1)
						[SNew(SCheckBox).IsChecked_Lambda([this]{return Data->StairSteps ? ECheckBoxState::Unchecked : ECheckBoxState::Checked;})
							.OnCheckStateChanged_Lambda([this](ECheckBoxState V){Data->StairSteps=V==ECheckBoxState::Checked ? 0 : Data->Treads();Changed();})
							[Text(TEXT("Auto steps"),11,FLinearColor::White)]]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0,0,8,1)
						[SNew(SCheckBox).IsChecked_Lambda([this]{return Data->bStairRails ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
							.OnCheckStateChanged_Lambda([this](ECheckBoxState V){Data->bStairRails=V==ECheckBoxState::Checked;Changed();})
							[Text(TEXT("Handrails"),11,FLinearColor::White)]]]
				]
				+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
					.ColorAndOpacity(Accent).Text_Lambda([this]
					{
						if (!Data->bEnabled) return FText::FromString(TEXT("The desk and chairs are at floor level."));
						FTSAVStagePlan Plan;
						FString Error;
						if (!Data->Plan(Plan,Error)) return FText::FromString(Error);
						FString Summary=FString::Printf(TEXT("%d decks   /   %d legs   /   %d custom decks   /   %s of skirt"),
							Plan.Decks.Num(),Plan.Legs,Plan.CustomDecks,*TSAVUnits::Length(Plan.SkirtCm));
						if (!Plan.Stairs.IsEmpty())
							Summary+=FString::Printf(TEXT("\n%d stair %s   /   %s run   /   %s %s rise"),
								Plan.Stairs.Num(),Plan.Stairs.Num()==1?TEXT("unit"):TEXT("units"),
								*TSAVUnits::Length(Data->Treads()*FTSAVStagePlan::TreadCm),
								*TSAVUnits::Number(TSAVUnits::Short(Data->Height/(Data->Treads()+1)),2),TSAVUnits::DetailUnit());
						return FText::FromString(Summary);
					})]];
		}
	private:
		TSharedRef<SWidget> Preset(int32 Feet)
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(12,8))
				.IsEnabled_Lambda([this,Feet]{return Feet*30.48f+.01f>=Data->TableSpan();})
				.ButtonColorAndOpacity(Idle)
				.OnClicked_Lambda([this,Feet]{Data->Width=Feet*30.48f;Data->Depth=243.84f;Changed();return FReply::Handled();})
				[SNew(STextBlock).ColorAndOpacity(FLinearColor::White).Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
					.Text_Lambda([Feet]{return FText::FromString(TSAVUnits::Number(TSAVUnits::ToDisplay(Feet*30.48),2)
						+TEXT(" x ")+TSAVUnits::Length(243.84,TSAVUnits::Feet()?0:2));})];
		}
		TSharedRef<SWidget> Field(FString Label,float* Value,bool bVertical=false)
		{
			auto Unit=[bVertical]{return float(bVertical?TSAVUnits::ShortCm(1.):TSAVUnits::ToCm(1.));};
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))
					.ColorAndOpacity(Muted).Text_Lambda([Label,bVertical]{return FText::FromString(Label+TEXT(" (")+(bVertical?TSAVUnits::DetailUnit():TSAVUnits::DistanceUnit())+TEXT(")"));})]
				+SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<float>>()).MinFractionalDigits(0).MaxFractionalDigits(4)
					.Value_Lambda([Value,Unit]{return *Value/Unit();})
					.OnValueCommitted_Lambda([this,Unit,Value](float V,ETextCommit::Type)
					{
						if(FMath::IsFinite(V)) *Value=FMath::Clamp(V*Unit(),0.f,10001.f);
						Changed();
					})];
		}
		FTSAVFOHStage* Data=nullptr;
		TFunction<void()> Changed;
	};

	class SStation final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SStation){} SLATE_ARGUMENT(UTSAVFOHWidget*,Owner) SLATE_END_ARGS()
		void Construct(const FArguments& Args)
		{
			Owner=Args._Owner;
			bEditing=Owner->Editing.IsValid();
			if (bEditing) Spec=Owner->Editing->GetFOHSpec();
			ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Ink)
				.Padding(18).HAlign(HAlign_Center).VAlign(VAlign_Center)
				[SNew(SBox).WidthOverride(570).MaxDesiredHeight(560)
				[SNew(SScrollBox)+SScrollBox::Slot()[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Text(TEXT("Front of house"),20,FLinearColor::White)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,18)[Text(TEXT("The three operator positions stay centered. Add tables on either side for extra equipment. The platform widens to fit."))]
					+SVerticalBox::Slot().AutoHeight()[FTSAVFOHUI::Editor(Spec,[this]{Error.Reset();})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,14,0,20)[SNew(STextBlock).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
						.ColorAndOpacity_Lambda([this]{return Error.IsEmpty()?Muted:FLinearColor(1,.5f,.25f);})
						.Text_Lambda([this]{return FText::FromString(Error.IsEmpty()?FString(TEXT("Use Top view to check stair landings and clearance around the platform.")):Error);})]
					+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,12,0)[Button(TEXT("Cancel"),[this]{Close();})]
						+SHorizontalBox::Slot().AutoWidth()[Button(bEditing?TEXT("Update FOH"):TEXT("Add FOH"),[this]{Apply();},true)]]
				]]]];
		}
	private:
		void Close() { if (Owner.IsValid()) Owner->RemoveFromParent(); }
		void Apply()
		{
			FTSAVStagePlan Plan;
			if (!Owner.IsValid() || !Spec.Plan(Plan,Error)) return;
			auto* GI=Owner->GetGameInstance();
			auto* History=GI ? GI->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;
			if(!History || !Owner->GetWorld()) { Error=TEXT("No active event."); return; }
			ATSAVEventScenery* Actor=Owner->Editing.Get();
			if (bEditing)
			{
				if (!Actor || Actor->GetSettings().Kind!=ETSAVEventPiece::ControlDesk)
				{ Error=TEXT("Select a front of house desk.");return; }
				auto* Meta=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
				if (!Meta || Meta->bLocked) { Error=TEXT("Unlock the desk first."); return; }
				const auto Before=Actor->CaptureTSAVState();
				const auto Settings=Actor->GetSettings();
				if (!Actor->Configure(Settings,Spec)) { Error=TEXT("Could not update the desk."); return; }
				History->CommitAppliedActorState(Actor,Before,FText::FromString(TEXT("Update FOH")),&Error);
				if (!Error.IsEmpty()) return;
			}
			else
			{
				FActorSpawnParameters Spawn;
				Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				auto Position=Owner->Placement;
				Position.Z=0;
				Actor=Owner->GetWorld()->SpawnActor<ATSAVEventScenery>(Position,FRotator::ZeroRotator,Spawn);
				auto* Identity=Actor?UTSAVSceneObjectComponent::EnsureForActor(Actor):nullptr;
				FTSAVEventPieceSettings Settings;
				Settings.Kind=ETSAVEventPiece::ControlDesk;
				Settings.Width=Spec.TableSpan();Settings.Depth=90;Settings.Height=134;
				if (Identity)
				{
					Identity->DisplayName=FText::FromString(TEXT("FOH | Workstation"));
					Identity->ObjectType=ETSAVObjectType::Scenic;
				}
				if(!Identity || !Actor->Configure(Settings,Spec) || !History->CommitSpawnedActor(Actor,FText::FromString(TEXT("Add FOH"))))
				{
					if(Actor)Actor->Destroy();
					Error=TEXT("Unable to add FOH. Check the platform and stair footprint against the room bounds.");return;
				}
			}
			if(auto* LP=Owner->GetOwningLocalPlayer())
				if(auto* Selection=LP->GetSubsystem<UTSAVSelectionSubsystem>()) Selection->SelectActor(Actor);
			Close();
		}
		TWeakObjectPtr<UTSAVFOHWidget> Owner;
		FTSAVFOHStage Spec;
		bool bEditing=false;
		FString Error;
	};
}

TSharedRef<SWidget> FTSAVFOHUI::Editor(FTSAVFOHStage& Spec,TFunction<void()> OnChange)
{
	return SNew(TSAVFOH::SDeck).Spec(&Spec).Changed(MoveTemp(OnChange));
}

TSharedRef<SWidget> UTSAVFOHWidget::RebuildWidget()
{
	return SNew(TSAVFOH::SStation).Owner(this);
}
