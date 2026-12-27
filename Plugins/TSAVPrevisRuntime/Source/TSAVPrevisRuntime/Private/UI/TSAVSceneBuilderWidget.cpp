// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVSceneBuilderWidget.h"
#include "UI/TSAVDialogStyle.h"
#include "UI/TSAVCalculation.h"
#include "TSAVMeasureField.h"
#include "Stage/TSAVStage.h"
#include "Drape/TSAVDrapeWidget.h"
#include "UI/TSAVMainWidget.h"
#include "Workbench/TSAVWorkbench.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "UI/TSAVF34Widget.h"
#include "UI/TSAVStageWidget.h"
#include "GameFramework/PlayerController.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#if WITH_EDITOR
#include "ScopedTransaction.h"
#endif

namespace TSAVSceneBuilder
{
	using EKind = ETSAVScenicKind;
	const FLinearColor Accent=TSAVDialog::Accent;
	const FLinearColor TextColor=TSAVDialog::Label;

	TSharedRef<SWidget> Label(const FString& Text, bool bTitle = false)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true)
			.Font(FCoreStyle::GetDefaultFontStyle(bTitle ? "Bold" : "Regular", bTitle ? 14 : 11))
			.ColorAndOpacity(bTitle ? Accent : TextColor);
	}

	FText KindName(EKind Kind)
	{
		static const TCHAR* Names[] = { TEXT("Simple stage deck"), TEXT("Stairs"), TEXT("Generic straight truss"), TEXT("Generic truss ring"),
			TEXT("Scaffold"), TEXT("Simple curtain (legacy)"), TEXT("Crowd barrier"), TEXT("Standing crowd"), TEXT("Stage lift"), TEXT("Moving rail"), TEXT("Modular flat"), TEXT("Arch"), TEXT("Sign"), TEXT("Drawing overlay"), TEXT("Traced wall") };
		return FText::FromString(Names[static_cast<int32>(Kind)]);
	}

	FString DisplayName(ATSAVSceneGenerator* Actor)
	{
		const auto* Identity = Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
		return Identity && !Identity->DisplayName.IsEmpty() ? Identity->DisplayName.ToString() : Actor->GetActorNameOrLabel();
	}

	template<typename T>
	TSharedRef<SWidget> Field(const FString& Name, T* Value, T Min, T Max)
	{
		return SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(Name)]
			+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(135)[SNew(SNumericEntryBox<T>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<T>>())
				.MinValue(Min).MaxValue(Max).MinFractionalDigits(0).MaxFractionalDigits(3)
				.Value_Lambda([Value] { return *Value; })
				.OnValueCommitted_Lambda([Value, Min, Max](T NewValue, ETextCommit::Type)
				{
					*Value = FMath::Clamp(NewValue, Min, Max);
				})]];
	}

	class SBuilder final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SBuilder) {}
			SLATE_ARGUMENT(UWorld*, World)
			SLATE_ARGUMENT(EKind, InitialKind)
			SLATE_EVENT(FSimpleDelegate, OnClose)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			World = Args._World;
			for (int32 I=0; I<=static_cast<int32>(EKind::Rail); ++I)
			{
				Kinds.Add(MakeShared<EKind>(static_cast<EKind>(I)));
			}
			ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(TSAVDialog::Panel).Padding(24)[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1)[Label(TEXT("Stage & scenery"), true)]
					+SHorizontalBox::Slot().AutoWidth().Padding(2,0)[SNew(SButton).ButtonStyle(TSAVDialog::CommandStyle())
						.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
						.Text(FText::FromString(TEXT("Back to event")))
						.Visibility(Args._OnClose.IsBound()?EVisibility::Visible:EVisibility::Collapsed)
						.OnClicked_Lambda([Close=Args._OnClose] { Close.ExecuteIfBound(); return FReply::Handled(); })]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)
					[SNew(SHorizontalBox).Visibility(World.IsValid() && World->IsGameWorld() ? EVisibility::Visible : EVisibility::Collapsed)
						+SHorizontalBox::Slot().Padding(0,0,6,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(TSAVDialog::Surface)
							.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
							.ContentPadding(FMargin(10,7))
							.Text(FText::FromString(TEXT("Stage and stairs")))
							.OnClicked_Lambda([this] { return OpenAssembly<UTSAVStageWidget>(static_cast<ATSAVStage*>(nullptr)); })]
						+SHorizontalBox::Slot().Padding(6,0,0,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(TSAVDialog::Surface)
							.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
							.ContentPadding(FMargin(10,7))
							.Text(FText::FromString(TEXT("F34 and motors")))
							.OnClicked_Lambda([this] { return OpenAssembly<UTSAVF34Widget>(static_cast<ATSAVF34Rig*>(nullptr)); })]
						+SHorizontalBox::Slot().Padding(12,0,0,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(TSAVDialog::Surface)
							.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
							.ContentPadding(FMargin(10,7))
							.Text(FText::FromString(TEXT("Pipe and drape")))
							.OnClicked_Lambda([this] { return OpenAssembly<UTSAVDrapeWidget>(static_cast<ATSAVDrape*>(nullptr)); })]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,10)[Label(TEXT("Choose a simple scenic shape below, or select an existing item on the right to edit it."))]
				+SVerticalBox::Slot().FillHeight(1)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1.35f).Padding(0,0,24,0)[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight().Padding(0,6)[SNew(SComboBox<TSharedPtr<EKind>>).ComboBoxStyle(TSAVDialog::ComboBoxStyle()).ItemStyle(TSAVDialog::ItemStyle()).ContentPadding(FMargin(8,6)).OptionsSource(&Kinds)
							.OnGenerateWidget_Lambda([](TSharedPtr<EKind> Kind) { return SNew(STextBlock).Text(KindName(*Kind)); })
							.OnSelectionChanged_Lambda([this](TSharedPtr<EKind> Kind,ESelectInfo::Type){ if (Kind) Reset(*Kind); })
							[SNew(STextBlock).Text_Lambda([this] { return KindName(Settings.Kind); })]]
						+SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox)
							+SScrollBox::Slot()[SAssignNew(Fields,SVerticalBox)]
							+SScrollBox::Slot().Padding(0,10)[Label(TEXT("New item placement"),true)]
							+SScrollBox::Slot()[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).HintText(FText::FromString(TEXT("Name for new item (optional)")))
								.Text_Lambda([this]{ return FText::FromString(NewName); })
								.OnTextChanged_Lambda([this](const FText& Value){ NewName=Value.ToString(); })]
							+SScrollBox::Slot()[SAssignNew(Placement,SVerticalBox)]]
						+SVerticalBox::Slot().AutoHeight().Padding(0,10)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(TSAVDialog::Action)
							.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
							.ContentPadding(FMargin(12,8))
							.Text_Lambda([this]{ return FText::FromString(TEXT("Add new ") + KindName(Settings.Kind).ToString().ToLower()); })
							.OnClicked_Lambda([this] { Create(); return FReply::Handled(); })]]
					+SHorizontalBox::Slot().FillWidth(1)[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight().Padding(0,6)[SNew(SHorizontalBox)
							+SHorizontalBox::Slot().FillWidth(1)[Label(TEXT("In this event"),true)]
							+SHorizontalBox::Slot().AutoWidth().Padding(2,0)[SNew(SButton).ButtonStyle(TSAVDialog::CommandStyle())
								.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
								.Text(FText::FromString(TEXT("Refresh")))
								.OnClicked_Lambda([this] { Refresh(); return FReply::Handled(); })]]
						+SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(Objects,SVerticalBox)]]
						+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).ColorAndOpacity(Accent).AutoWrapText(true)
							.Text_Lambda([this] { return FText::FromString(Current.IsValid() ? TEXT("Editing  /  ")+DisplayName(Current.Get()) : TEXT("No item selected for editing")); })]
						+SVerticalBox::Slot().AutoHeight().Padding(0,10)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(TSAVDialog::Action)
							.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
							.ContentPadding(FMargin(12,8))
							.Text(FText::FromString(TEXT("Update selected item in place"))).IsEnabled_Lambda([this]{ return Current.IsValid(); })
							.OnClicked_Lambda([this] { Apply(); return FReply::Handled(); })]]]
				+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).ColorAndOpacity(TextColor).Text_Lambda([this] { return FText::FromString(Message); }).AutoWrapText(true)]
			]];
			Reset(Args._InitialKind);
			Refresh();
		}

	private:
		// Replace this builder in the tool window. Keep viewport fallback for non-workbench hosts.
		template<class TWidget, class TActor>
		FReply OpenAssembly(TActor* Actor)
		{
			auto* Player=World.IsValid() ? World->GetFirstPlayerController() : nullptr;
			if (!Player || Nested.IsValid()) return FReply::Handled();
			if (auto* Tool=CreateWidget<TWidget>(Player))
			{
				Tool->Editing=Actor;
				Tool->Placement=FVector(X,Y,Z);
				TArray<UUserWidget*> Screens;
				UWidgetBlueprintLibrary::GetAllWidgetsOfClass(Player,Screens,UTSAVMainWidget::StaticClass(),true);
				for(auto* Screen:Screens)
				{
					auto* Main=CastChecked<UTSAVMainWidget>(Screen);
					auto* Desk=Main->GetWorkbench();
					if(!Desk || Main->GetOwningPlayer()!=Player)continue;
					// Opening another tool detaches the current builder. Keep this
					// Slate callback alive until OpenTool has released the old host.
					[[maybe_unused]] auto KeepAlive=AsShared();
					if(Desk->OpenTool(Tool))return FReply::Handled();
				}
				Tool->AddToViewport(220);
				Nested=Tool;
				RegisterActiveTimer(.15f,FWidgetActiveTimerDelegate::CreateSP(this,&SBuilder::RefreshAfterEditor));
			}
			return FReply::Handled();
		}

		EActiveTimerReturnType RefreshAfterEditor(double,float)
		{
			if (Nested.IsValid() && Nested->IsInViewport()) return EActiveTimerReturnType::Continue;
			Nested.Reset();
			Refresh();
			return EActiveTimerReturnType::Stop;
		}

		template<class TWidget, class TActor>
		int32 ShowAssemblies(const FString& Kind)
		{
			int32 Count=0;
			for (TActorIterator<TActor> It(World.Get()); It; ++It)
			{
				const TWeakObjectPtr<TActor> Actor(*It);
				const auto* Identity=It->template FindComponentByClass<UTSAVSceneObjectComponent>();
				if (!Identity) continue;
				const FString Caption=Identity->DisplayName.ToString()+TEXT("    /    ")+Kind+
					(Identity->bLocked ? TEXT("  (locked)") : TEXT(""));
				Objects->AddSlot().AutoHeight().Padding(0,3)
					[SNew(SButton).ButtonStyle(TSAVDialog::CommandStyle())
						.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Left).VAlign(VAlign_Center)
						.Text(FText::FromString(Caption)).IsEnabled(!Identity->bLocked)
						.OnClicked_Lambda([this,Actor]
						{
							if (Actor.IsValid()) return OpenAssembly<TWidget>(Actor.Get());
							return FReply::Handled();
						})];
				++Count;
			}
			return Count;
		}

		void Reset(EKind Kind)
		{
			Current.Reset();
			Settings = ATSAVSceneGenerator::Preset(Kind);
			NewName.Reset();
			Place();
			RefreshFields();
		}

		void RefreshFields()
		{
			Fields->ClearChildren();
			Placement->ClearChildren();
			const auto Kind = Settings.Kind;
			const bool bTruss = Kind == EKind::Truss || Kind == EKind::TrussRing;
			auto Add = [this](TSharedRef<SWidget> Widget){ Fields->AddSlot().AutoHeight().Padding(0,5)[Widget]; };
			if (Kind == EKind::Stage)
			{
				auto Sizes = SNew(SHorizontalBox);
				for (int32 Width : {16, 24, 32})
				{
					Sizes->AddSlot().FillWidth(1).Padding(2,0)
						[SNew(SButton).ButtonStyle(TSAVDialog::CommandStyle())
							.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
							.Text_Lambda([Width]
						{
							return FText::FromString(TSAVUnits::Feet() ? FString::Printf(TEXT("%d x %d ft"),Width,Width/2) :
								FString::Printf(TEXT("%.2f x %.2f m"),Width*.3048,Width*.1524));
						})
						.OnClicked_Lambda([this, Width]{ Settings.Width=Width*30.48f; Settings.Depth=Width*15.24f; return FReply::Handled(); })];
				}
				Add(Sizes);
			}
			const TCHAR* WidthLabel = Kind==EKind::TrussRing ? TEXT("Ring diameter") : bTruss || Kind==EKind::Rail ? TEXT("Length") : TEXT("Width");
			const TCHAR* DepthLabel = bTruss ? TEXT("Truss width") : Kind==EKind::Drape ? TEXT("Pleat depth") : Kind==EKind::Rail ? TEXT("Carriage width") : TEXT("Depth");
			const TCHAR* HeightLabel = Kind==EKind::Lift ? TEXT("Lift travel") : Kind==EKind::Crowd ? TEXT("Person height") : Kind==EKind::Rail ? TEXT("Carriage height") : TEXT("Height");
			Add(TSAVMeasure::Distance(FString(WidthLabel),Settings.Width,1.f,100000.f));
			Add(TSAVMeasure::Distance(FString(DepthLabel),Settings.Depth,1.f,100000.f));
			Add(TSAVMeasure::Distance(FString(HeightLabel),Settings.Height,1.f,100000.f));
			if (Kind!=EKind::Stairs && Kind!=EKind::Drape && Kind!=EKind::Crowd)
			{
				const TCHAR* Thickness = Kind==EKind::Stage || Kind==EKind::Lift ? TEXT("Deck thickness") : TEXT("Tube diameter");
				Add(TSAVMeasure::Distance(FString(Thickness),Settings.Thickness,0.1f,1000.f,TSAVMeasure::EKind::DetailCm));
			}
			if (Kind!=EKind::Stage && Kind!=EKind::Lift && Kind!=EKind::Rail)
			{
				const TCHAR* Count = Kind==EKind::Stairs ? TEXT("Steps") : Kind==EKind::Drape ? TEXT("Pleats") : Kind==EKind::Crowd ? TEXT("People per row") : TEXT("Sections");
				Add(Field(Count, &Settings.Columns, Kind==EKind::TrussRing ? 8 : 1, 100));
			}
			if (Kind == EKind::Scaffold || Kind == EKind::Crowd)
			{
				Add(Field(Kind==EKind::Scaffold ? TEXT("Levels") : TEXT("Rows"), &Settings.Rows, 1, 100));
				if (Kind == EKind::Crowd)
				{
					Add(SNew(STextBlock).ColorAndOpacity(Accent).Text_Lambda([this]{ return FText::FromString(FString::Printf(TEXT("%d people"), Settings.Columns * Settings.Rows)); }));
				}
			}
			if (Kind == EKind::Lift || Kind == EKind::Rail)
			{
				Add(SNew(SCheckBox).IsChecked_Lambda([this] { return Settings.bAnimate ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { Settings.bAnimate = State==ECheckBoxState::Checked; RefreshFields(); })[Label(TEXT("Animate continuously"))]);
				if (Settings.bAnimate) Add(Field(TEXT("Round trip (seconds)"), &Settings.PeriodSeconds, 0.1f, 86400.f));
				else Add(Field(TEXT("Position (0 = start, 1 = end)"), &Settings.Position, 0.f, 1.f));
			}
			auto At = [this](TSharedRef<SWidget> Widget){ Placement->AddSlot().AutoHeight().Padding(0,4)[Widget]; };
			At(SNew(SButton).ButtonStyle(TSAVDialog::CommandStyle())
				.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.Text(FText::FromString(TEXT("Suggest placement for this size"))).OnClicked_Lambda([this]{ Place(); return FReply::Handled(); }));
			At(TSAVMeasure::Distance(TEXT("Front / back  X"),X,-1000000.f,1000000.f));
			At(TSAVMeasure::Distance(TEXT("Left / right  Y"),Y,-1000000.f,1000000.f));
			At(TSAVMeasure::Distance(TEXT("Elevation  Z"),Z,-1000000.f,1000000.f));
			At(Field(TEXT("Turn (degrees)"),&Yaw,-360.f,360.f));
			At(TSAVMeasure::Distance(TEXT("Snap grid, 0 for off"),Grid,0.f,10000.f));
		}

		// Stage local -Y points into the audience. Match the event builder's orientation on blank projects.
		void Place()
		{
			const EKind Kind = Settings.Kind;
			FTransform Origin(FRotator(0,-90,0));
			FVector Dimensions=FVector::ZeroVector;
			const bool bStage=FTSAVStagePlan::FindLargest(World.Get(),Origin,Dimensions);
			Dimensions*=Origin.GetScale3D().GetAbs();
			const double HalfDepth=Dimensions.Y*.5;
			FVector Offset = FVector::ZeroVector;
			Grid = 0;
			if (Kind==EKind::Truss || Kind==EKind::TrussRing)
				Offset.Z = Dimensions.Z + 450.0;
			else if (bStage)
			{
				if (Kind==EKind::Stage)
					Offset.X = (Dimensions.X + Settings.Width) / 2.0;
				else if (Kind==EKind::Drape)
					Offset.Y = HalfDepth + Settings.Depth / 2.0 + 10.0;
				else
					Offset.Y = -HalfDepth - Settings.Depth / 2.0 - (Kind==EKind::Stairs ? 0.0 : Kind==EKind::Crowd ? 300.0 : 100.0);
			}
			Yaw = Origin.Rotator().Yaw;
			const FVector Position = Origin.GetLocation() + FRotator(0,Yaw,0).RotateVector(Offset);
			X=Position.X; Y=Position.Y; Z=Position.Z;
			Message = bStage ? TEXT("Suggested position relative to the largest visible stage. Check clearance after placing.")
				: TEXT("A first item starts at the room center. Truss starts overhead.");
		}

		UTSAVCommandSubsystem* Commands() const
		{
			auto* GI=World.IsValid()?World->GetGameInstance():nullptr;
			return GI ? GI->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;
		}

		void Refresh()
		{
			Objects->ClearChildren();
			if (!World.IsValid()) return;
			int32 Count=0;
			if (World->IsGameWorld())
			{
				Count+=ShowAssemblies<UTSAVStageWidget,ATSAVStage>(TEXT("Edit stage"));
				Count+=ShowAssemblies<UTSAVF34Widget,ATSAVF34Rig>(TEXT("Edit F34"));
				Count+=ShowAssemblies<UTSAVDrapeWidget,ATSAVDrape>(TEXT("Edit drape"));
			}
			for (TActorIterator<ATSAVSceneGenerator> It(World.Get()); It; ++It)
			{
				const TWeakObjectPtr<ATSAVSceneGenerator> Actor(*It);
				const auto* Identity = It->FindComponentByClass<UTSAVSceneObjectComponent>();
				const bool bLocked = Identity && Identity->bLocked;
				const FString Caption = FString::Printf(TEXT("%s    /    %s%s"), *DisplayName(*It), *KindName(It->Settings.Kind).ToString(), bLocked ? TEXT("  (locked)") : TEXT(""));
				Objects->AddSlot().AutoHeight().Padding(0,3)[SNew(SButton).ButtonStyle(TSAVDialog::CommandStyle())
					.TextStyle(TSAVDialog::CaptionStyle()).HAlign(HAlign_Left).VAlign(VAlign_Center)
					.Text(FText::FromString(Caption)).IsEnabled(!bLocked)
					.OnClicked_Lambda([this,Actor]
					{
						if (Actor.IsValid())
						{
							Current=Actor;
							Settings=Actor->Settings;
							Place();
							RefreshFields();
							Message=TEXT("Update keeps the current position. Add new creates a separate item at the placement shown.");
						}
						return FReply::Handled();
					})];
				++Count;
			}
			if (!Count) Objects->AddSlot().AutoHeight()[Label(TEXT("Add your first piece on the left. You can resize it here later."))];
		}

		bool IsReady()
		{
			if (Settings.Columns * Settings.Rows > 2500)
			{
				Message=TEXT("Reduce the row or section count to keep the total at or below 2,500.");
				return false;
			}
			if (!World.IsValid() || !ATSAVSceneGenerator::Validate(Settings))
			{
				Message=TEXT("Check the dimensions and counts before continuing.");
				return false;
			}
			return true;
		}

		void Create()
		{
			if (!IsReady()) return;
			if (!FMath::IsFinite(X) || !FMath::IsFinite(Y) || !FMath::IsFinite(Z) || !FMath::IsFinite(Yaw) || !FMath::IsFinite(Grid))
			{
				Message=TEXT("Check the new item placement values.");
				return;
			}
#if WITH_EDITOR
			const FScopedTransaction Transaction(FText::FromString(TEXT("Create scenery")));
			World->GetCurrentLevel()->Modify();
#endif
			FVector Location(X,Y,Z);
			if (Grid>0) Location=Location.GridSnap(Grid);
			FActorSpawnParameters Params;
			Params.ObjectFlags|=RF_Transactional;
			Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* Actor=World->SpawnActor<ATSAVSceneGenerator>(ATSAVSceneGenerator::StaticClass(),FTransform(FRotator(0,Yaw,0),Location),Params);
			if (!Actor) { Message=TEXT("Could not create scenery."); return; }
			Actor->Configure(Settings);
			Current=Actor;
			auto* Identity=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
			Identity->DisplayName=NewName.TrimStartAndEnd().IsEmpty()?KindName(Settings.Kind):FText::FromString(NewName.TrimStartAndEnd());
#if WITH_EDITOR
			Actor->SetActorLabel(Identity->DisplayName.ToString());
#endif
			if (auto* History=Commands())
			{
				if (!History->CommitSpawnedActor(Actor,FText::FromString(TEXT("Add scenery"))))
				{
					Actor->Destroy();
					Current.Reset();
					Message=TEXT("This scenery exceeds the selected room bounds.");
					return;
				}
				if (auto* Player = World->GetGameInstance()->GetFirstGamePlayer())
					if (auto* Selection = Player->GetSubsystem<UTSAVSelectionSubsystem>()) Selection->SelectActor(Actor);
			}
			const FVector Next = Actor->GetActorLocation() + FRotator(0,Yaw,0).RotateVector(FVector(Settings.Width+FMath::Max(Grid, 25.f),0,0));
			X=Next.X; Y=Next.Y;
			Message=FString::Printf(TEXT("Added %s. The next item will go beside it. Use Update to change this one."), *DisplayName(Actor));
			NewName.Reset();
			Refresh();
		}

		void Apply()
		{
			if (!Current.IsValid() || !IsReady()) return;
			const auto* Identity = Current->FindComponentByClass<UTSAVSceneObjectComponent>();
			if (Identity && Identity->bLocked) { Message=TEXT("Unlock the item before editing."); return; }
#if WITH_EDITOR
			const FScopedTransaction Transaction(FText::FromString(TEXT("Configure scenery")));
#endif
			const FString Before=Current->CaptureTSAVState();
			Current->Configure(Settings);
			if (auto* History=Commands())
			{
				History->CommitAppliedActorState(Current.Get(),Before,FText::FromString(TEXT("Resize scenery")),&Message);
				if (!Message.IsEmpty()) return;
			}
			Message=FString::Printf(TEXT("Updated %s in place. Return to the event to move it."), *DisplayName(Current.Get()));
		}
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<UUserWidget> Nested;
		TWeakObjectPtr<ATSAVSceneGenerator> Current;
		FTSAVScenicSettings Settings;
		TArray<TSharedPtr<EKind>> Kinds;
		TSharedPtr<SVerticalBox> Objects, Fields, Placement;
		FString NewName, Message;
		float X=0, Y=0, Z=0, Yaw=0, Grid=0;
	};
}

TSharedRef<SWidget> MakeTSAVSceneBuilder(UWorld* World,FSimpleDelegate Close,ETSAVScenicKind InitialKind)
{
	return SNew(TSAVSceneBuilder::SBuilder).World(World).OnClose(Close).InitialKind(InitialKind);
}

TSharedRef<SWidget> UTSAVSceneBuilderWidget::RebuildWidget()
{
	return MakeTSAVSceneBuilder(GetWorld(),FSimpleDelegate::CreateWeakLambda(this,[this] { RemoveFromParent(); }),InitialKind);
}
