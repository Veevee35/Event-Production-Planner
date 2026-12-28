// Copyright TSAV. All Rights Reserved.

#include "UI/TSAVMainWidget.h"
#include "UI/TSAVFirstEvent66.h"
#include "UI/TSAVLightGuide67.h"
#include "UI/TSAVSeatingTool.h"
#include "UI/TSAVCalculation.h"
#include "UI/TSAVMathField.h"
#include "Lighting/TSAVFixtureSharing.h"
#include "TSAVPanelStyle.h"
#include "TSAVWindowButtons.h"
#include "Components/NativeWidgetHost.h"
#include "Components/WindowTitleBarArea.h"
#include "Styling/CoreStyle.h"
#include "Core/TSAVUnits.h"
#include "Components/ScaleBox.h"
#include "Components/ScaleBoxSlot.h"
#include "UI/TSAVEquipmentWidget.h"
#include "Audio/TSAVAudio.h"
#include "Video/TSAVProjection.h"
#include "Lighting/TSAVBasicLights.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "UI/TSAVEventWidget.h"
#include "UI/TSAVProjectBrowserWidget.h"
#include "Scene/TSAVEventBuilder.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ComparisonUtility.h"
#include "UI/TSAVLightingShowWidget.h"
#include "UI/TSAVTimelineWidget.h"
#include "UI/TSAVLightConsoleWidget.h"
#include "UI/TSAVLightPatchWidget.h"
#include "UI/TSAVLightingMenu.h"
#include "TSAVOutputPolicy.h"
#include "Lighting/TSAVHouseLights.h"
#include "UI/TSAVRigWidget.h"
#include "UI/TSAVDMXNetworkWidget.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Lighting/TSAVLightingShow.h"
#include "UI/TSAVArtNetPanel.h"
#include "UI/TSAVSceneBuilderWidget.h"
#include "Drape/TSAVDrapeWidget.h"
#include "UI/TSAVFOHWidget.h"
#include "UI/TSAVCameraRiserWidget.h"
#include "UI/TSAVCableWidget.h"
#include "Cable/TSAVCableSubsystem.h"
#include "UI/TSAVLightPanel.h"
#include "Workbench/TSAVWorkbench.h"
#include "Interaction/TSAVViewerPreferences.h"
#include "Cable/TSAVCableSubsystem.h"
#include "Stage/TSAVStage.h"
#include "UI/TSAVStageWidget.h"
#include "Rigging/TSAVF34.h"
#include "UI/TSAVF34Widget.h"
#include "Imports/TSAVModel.h"
#include "Imports/TSAVModelWidget.h"
#include "Imports/TSAVRoomBounds.h"
#include "Imports/TSAVRoomPicker.h"
#include "UI/TSAVLaserWidget.h"

#include "TSAVPrevisRuntime.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SWindow.h"
#include "Engine/LocalPlayer.h"
#include "Engine/PointLight.h"
#include "Engine/DirectionalLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/RectLight.h"
#include "Engine/SpotLight.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVModeSubsystem.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSceneObjectActor.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Interaction/TSAVTransformGizmoActor.h"
#include "Project/TSAVProjectSubsystem.h"
#include "TSAVMediaSurfaceActor.h"
#include "TSAVStateSerializable.h"
#include "TSAVDMXFixture.h"
#include "TSAVDMXFixtureCatalog.h"
#include "TSAVLEDPanel.h"
#include "TSAVLEDWall.h"
#include "TSAVVideoSwitcher.h"
#include "Video/TSAVCameraActor.h"
#include "UI/TSAVMenuButton.h"
#include "UI/TSAVFixtureOptionButton.h"
#include "UI/TSAVLEDWallConfiguratorWidget.h"
#include "UI/TSAVOutlinerButton.h"
#include "UI/TSAVSwitcherInputButton.h"
#include "UI/TSAVSwitcherWidget.h"
#include "Video/TSAVConfidenceMonitor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVMainWidget)

namespace TSAVMainWidget::Private
{
	const FLinearColor ChromeColor = TSAVDialog::Chrome;
	const FLinearColor PanelColor = TSAVDialog::Panel;
	const FLinearColor AccentColor = TSAVDialog::Accent;
	const FLinearColor PrimaryTextColor = TSAVDialog::Label;
	const FLinearColor MutedTextColor = TSAVDialog::Muted;
	const FLinearColor ListColor = TSAVDialog::RowFill;

	enum ELEDWallFieldIndex : int32
	{
		LEDColumns,
		LEDRows,
		LEDPanelWidth,
		LEDPanelHeight,
		LEDPanelDepth,
		LEDPanelResolutionX,
		LEDPanelResolutionY,
		LEDPanelGap,
		LEDBorder,
		LEDRoundRadius,
		LEDCanvasWidth,
		LEDCanvasHeight,
		LEDCanvasX,
		LEDCanvasY,
		LEDColumnSeams,
		LEDRowSeams,
		LEDCurvedColumns,
		LEDCurveAnglesA,
		LEDCurveAnglesB,
		LEDFlatRows,
		LEDEmissiveStrength,
		LEDFieldCount,
	};

	FString JoinFloatValues(const TArray<float>& Values)
	{
		TArray<FString> Parts;
		Parts.Reserve(Values.Num());
		for (const float Value : Values) { Parts.Add(FString::SanitizeFloat(Value, 2)); }
		return FString::Join(Parts, TEXT(", "));
	}

	FString JoinEnabledIndices(const TArray<bool>& Values)
	{
		TArray<FString> Parts;
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			if (Values[Index]) { Parts.Add(FString::FromInt(Index + 1)); }
		}
		return FString::Join(Parts, TEXT(", "));
	}

	TArray<float> ParseAngles(const FString& Text, const int32 Count)
	{
		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT(","), false);
		TArray<float> Values;
		Values.SetNumZeroed(FMath::Max(Count, 0));
		for (int32 Index = 0; Index < Values.Num() && Index < Parts.Num(); ++Index)
		{
			Values[Index] = FMath::GridSnap(FMath::Clamp(FCString::Atof(*Parts[Index].TrimStartAndEnd()), -90.0f, 90.0f), 0.5f);
		}
		return Values;
	}

	TArray<bool> ParseEnabledIndices(const FString& Text, const int32 Count)
	{
		TArray<bool> Values;
		Values.Init(false, FMath::Max(Count, 0));
		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT(","), true);
		for (const FString& Part : Parts)
		{
			const int32 Index = FCString::Atoi(*Part.TrimStartAndEnd()) - 1;
			if (Values.IsValidIndex(Index)) { Values[Index] = true; }
		}
		return Values;
	}

	UTextBlock* CreateText(UWidgetTree& Tree, const FText& Text, const int32 FontSize, const FLinearColor& Color, bool bEmphasis=true)
	{
		UTextBlock* TextBlock = Tree.ConstructWidget<UTextBlock>();
		TextBlock->SetText(Text);
		TextBlock->SetColorAndOpacity(Color);
		TextBlock->SetFont(FCoreStyle::GetDefaultFontStyle(bEmphasis ? "Bold" : "Regular", FontSize));
		return TextBlock;
	}

	// Evenly spaced controls with no extra gutter on the outside of a row.
	void AddCell(UHorizontalBox& Row, UButton* Button)
	{
		const bool bFirst = Row.GetChildrenCount() == 0;
		auto* Cell = Row.AddChildToHorizontalBox(Button);
		Cell->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Cell->SetPadding(FMargin(bFirst ? 0.f : 5.f,0,0,0));
	}

	UButton* CreateModeButton(UWidgetTree& Tree, const FText& Label)
	{
		UButton* Button = Tree.ConstructWidget<UButton>();
		auto* Caption = CreateText(Tree, Label, 11, PrimaryTextColor);
		Caption->SetJustification(ETextJustify::Center);
		Caption->SetAutoWrapText(true);
		Button->SetContent(Caption);
		TSAVPanel::Button(*Button, TSAVDialog::Surface, FMargin(5,7), HAlign_Fill);
		return Button;
	}

	UEditableTextBox* CreateEditField(UWidgetTree& Tree, const FText& Hint, ETSAVNumber Kind=ETSAVNumber::Text)
	{
		UEditableTextBox* Field = Kind==ETSAVNumber::Text ? Tree.ConstructWidget<UEditableTextBox>() : Tree.ConstructWidget<UTSAVMathField>();
		if (auto* Numeric=Cast<UTSAVMathField>(Field)) Numeric->Kind=Kind;
		Field->SetHintText(Hint);
		TSAVPanel::Field(*Field);
		Field->SetSelectAllTextWhenFocused(true);
		Field->SetClearKeyboardFocusOnCommit(true);
		return Field;
	}

	void AddLabeledField(UWidgetTree& Tree, UVerticalBox& Parent, const FText& Label, UEditableTextBox& Field)
	{
		UTextBlock* LabelText = CreateText(Tree, Label, 10, MutedTextColor);
		if (UVerticalBoxSlot* LabelSlot = Parent.AddChildToVerticalBox(LabelText))
		{
			LabelSlot->SetPadding(FMargin(0.0f, 5.0f, 0.0f, 2.0f));
		}
		Parent.AddChildToVerticalBox(&Field);
	}

	void AddCanvasPanel(
		UCanvasPanel& Canvas,
		UWidget& Widget,
		const FAnchors& Anchors,
		const FMargin& Offsets,
		const FVector2D& Alignment = FVector2D::ZeroVector,
		const int32 ZOrder = 0)
	{
		UCanvasPanelSlot* Slot = Canvas.AddChildToCanvas(&Widget);
		Slot->SetAnchors(Anchors);
		Slot->SetOffsets(Offsets);
		Slot->SetAlignment(Alignment);
		Slot->SetZOrder(ZOrder);
	}

	AActor* GetSelectedActor(const UUserWidget& Widget)
	{
		const ULocalPlayer* LocalPlayer = Widget.GetOwningLocalPlayer();
		const UTSAVSelectionSubsystem* Selection = LocalPlayer ? LocalPlayer->GetSubsystem<UTSAVSelectionSubsystem>() : nullptr;
		return Selection ? Selection->GetPrimarySelection() : nullptr;
	}
}

TSharedRef<SWidget> UTSAVMainWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("Main application widget rebuilt (tree=%s, root=%s)."),
		WidgetTree ? TEXT("valid") : TEXT("null"),
		WidgetTree && WidgetTree->RootWidget ? TEXT("valid") : TEXT("null"));

	return Super::RebuildWidget();
}

void UTSAVMainWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if(!GIsEditor && GetWorld() && GetWorld()->GetGameViewport())
		if(auto Window=GetWorld()->GetGameViewport()->GetWindow())
			Window->SetTitle(FText::FromString(TEXT("Event Production Planner")));
	TSAVUnits::OnChanged().RemoveAll(this);
	TSAVUnits::OnChanged().AddUObject(this,&UTSAVMainWidget::UnitsChanged);
	if(!FApp::IsUnattended()||FParse::Param(FCommandLine::Get(),TEXT("TSAVWorkbenchQA"))||FParse::Param(FCommandLine::Get(),TEXT("TSAVPatchQA"))||FParse::Param(FCommandLine::Get(),TEXT("TSAVPlannerWindowQA"))||FParse::Param(FCommandLine::Get(),TEXT("TSAVBoxQA")))
	{
		Workbench=MakeShared<FTSAVWorkbench>();
		Workbench->Init(GetOwningPlayer(),[Weak=TWeakObjectPtr<UTSAVMainWidget>(this)](ETSAVMenuAction A)
		{ if(Weak.IsValid())Weak->HandleMenuActionClicked(A); });
		ContextToolPanel->RemoveFromParent();
		Workbench->SetDetails(ContextToolPanel);
	}
	UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("Main application widget constructed."));

	if (ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
	{
		if (UTSAVSelectionSubsystem* SelectionSubsystem = LocalPlayer->GetSubsystem<UTSAVSelectionSubsystem>())
		{
			SelectionSubsystem->OnSelectionChanged.AddUniqueDynamic(this, &UTSAVMainWidget::HandleSelectionChanged);
			UpdateInspector(SelectionSubsystem->GetPrimarySelection());
		}
	}

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UTSAVModeSubsystem* ModeSubsystem = GameInstance->GetSubsystem<UTSAVModeSubsystem>())
		{
			ModeSubsystem->OnModeChanged.AddUniqueDynamic(this, &UTSAVMainWidget::HandleModeChanged);
			HandleModeChanged(ModeSubsystem->GetMode(), ModeSubsystem->GetMode());
		}
		if (UTSAVCommandSubsystem* CommandSubsystem = GameInstance->GetSubsystem<UTSAVCommandSubsystem>())
		{
			CommandSubsystem->OnObjectChanged.AddUniqueDynamic(this, &UTSAVMainWidget::HandleCommandObjectChanged);
			CommandSubsystem->OnHistoryChanged.AddUniqueDynamic(this, &UTSAVMainWidget::HandleCommandHistoryChanged);
		}
		if (UTSAVProjectSubsystem* ProjectSubsystem = GameInstance->GetSubsystem<UTSAVProjectSubsystem>())
		{
			ProjectSubsystem->OnProjectChanged.AddUniqueDynamic(this, &UTSAVMainWidget::HandleProjectChanged);
		}
	}
	RefreshOutliner();
	RefreshProjectStatus();
	RefreshShortcutLabels();
	if ((!FApp::IsUnattended() && FTSAVViewerPreferences::Get().bBuilder) || FParse::Param(FCommandLine::Get(),TEXT("TSAVWelcome")))
	{
		ShowEventSetup();
	}
}

void UTSAVMainWidget::NativeDestruct()
{
	CloseProduction();
	CloseSettings();
	TSAVUnits::OnChanged().RemoveAll(this);
	Workbench.Reset();
	FScreenshotRequest::OnScreenshotRequestProcessed().RemoveAll(this);
	if(GetWorld()) GetWorld()->GetTimerManager().ClearTimer(ExportNotice);
	if (ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
	{
		if (UTSAVSelectionSubsystem* SelectionSubsystem = LocalPlayer->GetSubsystem<UTSAVSelectionSubsystem>())
		{
			SelectionSubsystem->OnSelectionChanged.RemoveDynamic(this, &UTSAVMainWidget::HandleSelectionChanged);
		}
	}

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UTSAVModeSubsystem* ModeSubsystem = GameInstance->GetSubsystem<UTSAVModeSubsystem>())
		{
			ModeSubsystem->OnModeChanged.RemoveDynamic(this, &UTSAVMainWidget::HandleModeChanged);
		}
		if (UTSAVCommandSubsystem* CommandSubsystem = GameInstance->GetSubsystem<UTSAVCommandSubsystem>())
		{
			CommandSubsystem->OnObjectChanged.RemoveDynamic(this, &UTSAVMainWidget::HandleCommandObjectChanged);
			CommandSubsystem->OnHistoryChanged.RemoveDynamic(this, &UTSAVMainWidget::HandleCommandHistoryChanged);
		}
		if (UTSAVProjectSubsystem* ProjectSubsystem = GameInstance->GetSubsystem<UTSAVProjectSubsystem>())
		{
			ProjectSubsystem->OnProjectChanged.RemoveDynamic(this, &UTSAVMainWidget::HandleProjectChanged);
		}
	}

	Super::NativeDestruct();
}

void UTSAVMainWidget::BuildLayout()
{
	using namespace TSAVMainWidget::Private;

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("TSAVRootCanvas"));
	RootCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = RootCanvas;

	UBorder* TopBar = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(),TEXT("EditorTitleBar"));
	TopBar->SetBrushColor(ChromeColor);
	TopBar->SetPadding(FMargin(12,6,6,6));
	auto* TopRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	TopBar->SetContent(TopRow);
	// Fit the menu and tools as one row, leaving the OS controls at their full hit size.
	auto* FitBar = WidgetTree->ConstructWidget<UScaleBox>();
	FitBar->SetStretch(EStretch::ScaleToFit);
	FitBar->SetStretchDirection(EStretchDirection::DownOnly);
	TopRow->AddChildToHorizontalBox(FitBar)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* TopBarContent = WidgetTree->ConstructWidget<UHorizontalBox>();
	if(auto* FitSlot=Cast<UScaleBoxSlot>(FitBar->AddChild(TopBarContent)))
	{
		FitSlot->SetHorizontalAlignment(HAlign_Fill);
		FitSlot->SetVerticalAlignment(VAlign_Center);
	}
	if (!GIsEditor)
	{
		auto* Controls = WidgetTree->ConstructWidget<UNativeWidgetHost>(UNativeWidgetHost::StaticClass(),TEXT("WindowControls"));
		Controls->SetContent(TSAVWindow::Buttons(GetWorld()->GetGameViewport(),
			FSimpleDelegate::CreateUObject(this,&UTSAVMainWidget::HandleMenuActionClicked,ETSAVMenuAction::Quit)));
		TopRow->AddChildToHorizontalBox(Controls)->SetPadding(FMargin(8,0,0,0));
	}
	AddCanvasPanel(*RootCanvas, *TopBar, FAnchors(0.0f, 0.0f, 1.0f, 0.0f), FMargin(0.0f, 0.0f, 0.0f, 42.0f), FVector2D::ZeroVector, 10);

	const FString IconPath=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/
		(FPlatformProperties::RequiresCookedData()?TEXT("../ShowPlanner/AppIcon.png"):TEXT("Build/ShowPlanner/AppIcon.png")));
	if(FApp::CanEverRender() && FPaths::FileExists(IconPath))
	{
		if(auto* Icon=FImageUtils::ImportFileAsTexture2D(IconPath))
		{
			auto* Badge=WidgetTree->ConstructWidget<UImage>();
			Badge->SetBrushFromTexture(Icon);
			Badge->SetDesiredSizeOverride(FVector2D(30,30));
			TopBarContent->AddChildToHorizontalBox(Badge)->SetPadding(FMargin(0,0,8,0));
		}
	}
	UTextBlock* AppTitle = CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "AppTitle", "Event Production Planner"), 14, AccentColor);
	auto* TitleArea = WidgetTree->ConstructWidget<UWindowTitleBarArea>();
	TitleArea->SetWindowButtonsEnabled(false);
	AppTitle->SetVisibility(ESlateVisibility::HitTestInvisible);
	TitleArea->SetContent(AppTitle);
	if (UHorizontalBoxSlot* TitleSlot = TopBarContent->AddChildToHorizontalBox(TitleArea))
	{
		TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 16.0f, 0.0f));
		TitleSlot->SetVerticalAlignment(VAlign_Center);
	}

	MenuAnchors.Reset();
#define TSAV_ADD_TOP_MENU(Label, Handler) \
	do \
	{ \
		UButton* Button = WidgetTree->ConstructWidget<UButton>(); \
		Button->SetContent(CreateText(*WidgetTree, FText::FromString(TEXT(Label)), 11, PrimaryTextColor)); \
		TSAVPanel::Button(*Button, ListColor, FMargin(8,6)); \
		TSAVPanel::Menu(*Button,false); \
		Button->OnClicked.AddDynamic(this, &UTSAVMainWidget::Handler); \
		MenuAnchors.Add(Button); \
		if (UHorizontalBoxSlot* ButtonSlot = TopBarContent->AddChildToHorizontalBox(Button)) \
		{ \
			ButtonSlot->SetPadding(FMargin(1.0f, 0.0f)); \
			ButtonSlot->SetVerticalAlignment(VAlign_Center); \
		} \
	} while (false)

	TSAV_ADD_TOP_MENU("File", FileMenuClicked);
	TSAV_ADD_TOP_MENU("Edit", EditMenuClicked);
	TSAV_ADD_TOP_MENU("Build", BuildMenuClicked);
	TSAV_ADD_TOP_MENU("LED", LEDMenuClicked);
	TSAV_ADD_TOP_MENU("Lighting", LightingMenuClicked);
	TSAV_ADD_TOP_MENU("Video", VideoMenuClicked);
	TSAV_ADD_TOP_MENU("Camera", CameraMenuClicked);
	TSAV_ADD_TOP_MENU("View", ViewMenuClicked);

#undef TSAV_ADD_TOP_MENU

	auto AddTool=[&](UHorizontalBox* Bar,const TCHAR* Text,ETSAVMenuAction Action,bool bPrimary=false)
	{
		auto* Button=ActionButton(Text,Action,bPrimary);
		// These rows already scale to fit. Wrapping a label would shrink the entire row.
		auto* TextLabel=CastChecked<UTextBlock>(Button->GetContent());
		TextLabel->SetAutoWrapText(false);
		if(Action==ETSAVMenuAction::Presentation)
		{
			Button->SetBackgroundColor(TSAVDialog::WarmAccent);
			TextLabel->SetColorAndOpacity(TSAVDialog::Chrome);
		}
		// Separate file history, workspace tools and view modes without
		// adding more labels or shrinking the native window controls.
		if(Action==ETSAVMenuAction::Undo || Action==ETSAVMenuAction::Settings ||
			Action==ETSAVMenuAction::FitAll || Action==ETSAVMenuAction::HouseBright ||
			Action==ETSAVMenuAction::OpenTimeline)
		{
			auto* Rule=WidgetTree->ConstructWidget<USizeBox>();
			Rule->SetWidthOverride(1);
			auto* Line=WidgetTree->ConstructWidget<UBorder>();
			Line->SetPadding(FMargin(0));
			Line->SetBrushColor(TSAVDialog::EdgeColor);
			Rule->SetContent(Line);
			Bar->AddChildToHorizontalBox(Rule)->SetPadding(FMargin(6,4));
		}
		UHorizontalBoxSlot* SlotForTool=Bar->AddChildToHorizontalBox(Button);
		SlotForTool->SetPadding(FMargin(2,0));
	};
	auto* TopActions=WidgetTree->ConstructWidget<UHorizontalBox>();
	auto* ActionsSlot=TopBarContent->AddChildToHorizontalBox(TopActions);
	ActionsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ActionsSlot->SetHorizontalAlignment(HAlign_Right);
	ActionsSlot->SetVerticalAlignment(VAlign_Center);
	ActionsSlot->SetPadding(FMargin(14,0,0,0));
	BlindStatus=ActionButton(TEXT("BLIND"),ETSAVMenuAction::OpenLightConsole);
	BlindStatus->SetBackgroundColor(FLinearColor(.58f,.22f,.015f));
	BlindStatus->SetToolTipText(FText::FromString(TEXT("The 3D viewer is previewing lights. Open the Light console to exit Blind.")));
	BlindStatus->SetVisibility(ESlateVisibility::Collapsed);
	TopActions->AddChildToHorizontalBox(BlindStatus)->SetPadding(FMargin(2,0));
	ArtNetStatus=ActionButton(TEXT("Art-Net"),ETSAVMenuAction::ArtNetOutput);
    ArtNetDark=ActionButton(TEXT("Blackout"),ETSAVMenuAction::ArtNetDark);
	ArtNetText->SetAutoWrapText(false);
    ArtNetStatus->SetVisibility(ESlateVisibility::Collapsed);
    ArtNetDark->SetVisibility(ESlateVisibility::Collapsed);
    TopActions->AddChildToHorizontalBox(ArtNetStatus)->SetPadding(FMargin(2,0));
    TopActions->AddChildToHorizontalBox(ArtNetDark)->SetPadding(FMargin(2,0));
    ArtNetDark->SetBackgroundColor(TSAVDialog::Danger);
    LastArtState=INDEX_NONE;
    AddTool(TopActions,TSAVUnits::Feet()?TEXT("Units / ft + lb"):TEXT("Units / metric"),ETSAVMenuAction::ToggleUnits);
	AddTool(TopActions,TEXT("New event"),ETSAVMenuAction::GuidedEvent);
	AddTool(TopActions,TEXT("Edit show"),ETSAVMenuAction::EditShow,true);
	AddTool(TopActions,TEXT("Open"),ETSAVMenuAction::LoadProject);
	AddTool(TopActions,TEXT("Save"),ETSAVMenuAction::SaveProject);
	AddTool(TopActions,TEXT("Undo"),ETSAVMenuAction::Undo);
	AddTool(TopActions,TEXT("Redo"),ETSAVMenuAction::Redo);
	AddTool(TopActions,TEXT("Find"),ETSAVMenuAction::FindTool);
	OutputStatus=ActionButton(TEXT("Outputs"),ETSAVMenuAction::OutputReview);
	OutputStatus->SetToolTipText(FText::FromString(TEXT("Private rehearsal and output permissions")));
	TopActions->AddChildToHorizontalBox(OutputStatus)->SetPadding(FMargin(2,0));
	AddTool(TopActions,TEXT("Settings"),ETSAVMenuAction::Settings);
	AddTool(TopActions,TEXT("Present"),ETSAVMenuAction::Presentation);
	MenuDismiss=WidgetTree->ConstructWidget<UButton>();
	MenuDismiss->SetBackgroundColor(FLinearColor::Transparent);
	MenuDismiss->OnClicked.AddDynamic(this,&UTSAVMainWidget::OutsideMenu);
	AddCanvasPanel(*RootCanvas,*MenuDismiss,FAnchors(0,0,1,1),FMargin(0,42,0,0),FVector2D::ZeroVector,49);
	MenuDismiss->SetVisibility(ESlateVisibility::Collapsed);

	MenuPopup = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TopMenuPopup"));
	MenuPopup->SetBrush(FSlateRoundedBoxBrush(TSAVDialog::Panel,7.f,TSAVDialog::EdgeColor,1.f));
	MenuPopup->SetPadding(FMargin(6.0f));
	MenuPopupEntries = WidgetTree->ConstructWidget<UVerticalBox>();
	auto* MenuScroll=WidgetTree->ConstructWidget<UScrollBox>();
	TSAVPanel::Scroll(*MenuScroll);
	MenuScroll->AddChild(MenuPopupEntries);
	MenuPopup->SetContent(MenuScroll);
	MenuPopupSlot = RootCanvas->AddChildToCanvas(MenuPopup);
	MenuPopupSlot->SetAnchors(FAnchors(0.0f, 0.0f));
	MenuPopupSlot->SetOffsets(FMargin(160.0f, 42.0f, 235.0f, 300.0f));
	MenuPopupSlot->SetZOrder(50);
	MenuPopup->SetVisibility(ESlateVisibility::Collapsed);

	UBorder* LeftPanel = WidgetTree->ConstructWidget<UBorder>();
	LeftPanel->SetBrushColor(PanelColor);
	LeftPanel->SetPadding(FMargin(12.0f));
	UVerticalBox* LeftContent = WidgetTree->ConstructWidget<UVerticalBox>();
	LeftPanel->SetContent(LeftContent);
	AddCanvasPanel(*RootCanvas, *LeftPanel, FAnchors(0.0f, 0.0f, 0.0f, 1.0f), FMargin(0.0f, 43.0f, 250.0f, 31.0f), FVector2D::ZeroVector, 5);

	LeftContent->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "OutlinerHeader", "Event objects"), 14, PrimaryTextColor));
	OutlinerSelectionText = CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "NothingSelected", "No object selected"), 11, MutedTextColor, false);
	if (UVerticalBoxSlot* SelectionSlot = LeftContent->AddChildToVerticalBox(OutlinerSelectionText))
	{
		SelectionSlot->SetPadding(FMargin(0, 4, 0, 10));
	}
	ObjectSearch=CreateEditField(*WidgetTree,FText::FromString(TEXT("Find an object or type")));
	ObjectSearch->OnTextChanged.AddDynamic(this,&UTSAVMainWidget::FilterScene);
	LeftContent->AddChildToVerticalBox(ObjectSearch)->SetPadding(FMargin(0,0,0,6));
	OutlinerSelectionText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	OutlinerSelectionText->SetClipping(EWidgetClipping::ClipToBounds);
	UScrollBox* OutlinerScroll = WidgetTree->ConstructWidget<UScrollBox>();
	TSAVPanel::Scroll(*OutlinerScroll);
	OutlinerEntries = WidgetTree->ConstructWidget<UVerticalBox>();
	OutlinerScroll->AddChild(OutlinerEntries);
	if (UVerticalBoxSlot* OutlinerSlot = LeftContent->AddChildToVerticalBox(OutlinerScroll))
	{
		OutlinerSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		OutlinerSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
	}

	AddQuickTools(LeftContent);
	UBorder* ViewBar=WidgetTree->ConstructWidget<UBorder>();
	ViewBar->SetBrushColor(ChromeColor);
	ViewBar->SetPadding(FMargin(6,5));
	auto* Views=WidgetTree->ConstructWidget<UHorizontalBox>();
	// Use the real width between the sidebars, including when DPI scaling
	// gives a tall window fewer Slate units than the view buttons require.
	auto* FitViews=WidgetTree->ConstructWidget<UScaleBox>();
	FitViews->SetStretch(EStretch::ScaleToFit);
	FitViews->SetStretchDirection(EStretchDirection::DownOnly);
	ViewBar->SetContent(FitViews);
	if(auto* FitSlot=Cast<UScaleBoxSlot>(FitViews->AddChild(Views)))
	{
		FitSlot->SetHorizontalAlignment(HAlign_Left);
		FitSlot->SetVerticalAlignment(VAlign_Center);
	}
	AddCanvasPanel(*RootCanvas,*ViewBar,FAnchors(0,0,1,0),FMargin(250,43,300,43),FVector2D::ZeroVector,6);
	AddTool(Views,TEXT("Overview"),ETSAVMenuAction::Angle);
	AddTool(Views,TEXT("Audience"),ETSAVMenuAction::Audience);
	AddTool(Views,TEXT("Front"),ETSAVMenuAction::Front);
	AddTool(Views,TEXT("Top"),ETSAVMenuAction::Top);
	AddTool(Views,TEXT("Fit all"),ETSAVMenuAction::FitAll);
	AddTool(Views,TEXT("Focus"),ETSAVMenuAction::FrameSelection);
	AddTool(Views,TEXT("House up"),ETSAVMenuAction::HouseBright);
	AddTool(Views,TEXT("House dim"),ETSAVMenuAction::HouseDim);
	AddTool(Views,TEXT(""),ETSAVMenuAction::CableOverlay);
	AddTool(Views,TEXT("Save image"),ETSAVMenuAction::ExportImage);
	AddTool(Views,TEXT("Timeline"),ETSAVMenuAction::OpenTimeline,true);
	AddTool(Views,TEXT("Show planner"),ETSAVMenuAction::ShowPlanner,true);
	AddTool(Views,TEXT("Crew"),ETSAVMenuAction::CrewDesk,true);

	UBorder* RightPanel = WidgetTree->ConstructWidget<UBorder>();
	RightPanel->SetBrushColor(PanelColor);
	RightPanel->SetPadding(FMargin(12.0f));
	auto* Inspector = WidgetTree->ConstructWidget<UVerticalBox>();
	RightPanel->SetContent(Inspector);
	InspectorTitleText = CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "InspectorHeader", "Inspector"), 14, PrimaryTextColor);
	Inspector->AddChildToVerticalBox(InspectorTitleText)->SetPadding(FMargin(0,0,0,8));
	UScrollBox* InspectorScroll = WidgetTree->ConstructWidget<UScrollBox>();
	TSAVPanel::Scroll(*InspectorScroll);
	UVerticalBox* InspectorContent = WidgetTree->ConstructWidget<UVerticalBox>();
	InspectorScroll->AddChild(InspectorContent);
	DetailsScroll=InspectorScroll;
	Inspector->AddChildToVerticalBox(InspectorScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	AddCanvasPanel(*RootCanvas, *RightPanel, FAnchors(1.0f, 0.0f, 1.0f, 1.0f), FMargin(-300.0f, 43.0f, 300.0f, 31.0f), FVector2D::ZeroVector, 5);

	InspectorBodyText = CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "InspectorEmpty", "Select an object in the room or the list to edit its properties."), 11, MutedTextColor, false);
	InspectorBodyText->SetAutoWrapText(true);
	if (UVerticalBoxSlot* InspectorSlot = InspectorContent->AddChildToVerticalBox(InspectorBodyText))
	{
		InspectorSlot->SetPadding(FMargin(0,0,0,6));
	}

	WelcomeTools=WidgetTree->ConstructWidget<UVerticalBox>();
	InspectorContent->AddChildToVerticalBox(WelcomeTools);
	TransformPanel=WidgetTree->ConstructWidget<UVerticalBox>();
	InspectorContent->AddChildToVerticalBox(TransformPanel);
	auto* Tools=WidgetTree->ConstructWidget<UHorizontalBox>();
	TransformPanel->AddChildToVerticalBox(Tools)->SetPadding(FMargin(0,6,0,8));
	TransformButtons.Reset();
	auto TransformTool=[&](const TCHAR* Label, ETSAVMenuAction Action)
	{
		auto* Button=ActionButton(Label,Action);
		TSAVPanel::Button(*Button,TSAVDialog::Surface,FMargin(2,7));
		AddCell(*Tools,Button);
		TransformButtons.Add(Action,Button);
	};
	TransformTool(TEXT("Move"),ETSAVMenuAction::TranslateTool);
	TransformTool(TEXT("Rotate"),ETSAVMenuAction::RotateTool);
	TransformTool(TEXT("Scale"),ETSAVMenuAction::ScaleTool);
	TransformTool(TEXT("Copy"),ETSAVMenuAction::DuplicateSelection);
	RefreshTransformButtons();
	NameField = CreateEditField(*WidgetTree, NSLOCTEXT("TSAVPreVis", "NameHint", "Object name"));
	NameField->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::NameCommitted);
	AddLabeledField(*WidgetTree, *TransformPanel, NSLOCTEXT("TSAVPreVis", "NameLabel", "NAME"), *NameField);

	auto AddTransformRow = [&](const FText& Label, TArray<TObjectPtr<UEditableTextBox>>& Fields)
	{
		auto* Header=CreateText(*WidgetTree, Label, 10, MutedTextColor);
		if(&Fields==&LocationFields)LocationCaption=Header;
		TransformPanel->AddChildToVerticalBox(Header)->SetPadding(FMargin(0,7,0,2));
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		if (UVerticalBoxSlot* RowSlot = TransformPanel->AddChildToVerticalBox(Row))
		{
			RowSlot->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 3.0f));
		}
		const TCHAR* AxisLabels[] = { TEXT("X"), TEXT("Y"), TEXT("Z") };
		for (const TCHAR* AxisLabel : AxisLabels)
		{
			UEditableTextBox* Field = CreateEditField(*WidgetTree, FText::FromString(AxisLabel));
			Field->SetToolTipText(TSAVCalc::Hint());
			Fields.Add(Field);
			if (UHorizontalBoxSlot* FieldSlot = Row->AddChildToHorizontalBox(Field))
			{
				FieldSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				FieldSlot->SetPadding(FMargin(1.0f));
			}
		}
	};

	AddTransformRow(FText::FromString(FString::Printf(TEXT("POSITION (%s)     X  /  Y  /  HEIGHT"),TSAVUnits::DistanceUnit())), LocationFields);
	AddTransformRow(NSLOCTEXT("TSAVPreVis", "RotationLabel", "ROTATION (deg)    PITCH  /  YAW  /  ROLL"), RotationFields);
	AddTransformRow(NSLOCTEXT("TSAVPreVis", "ScaleLabel", "SCALE                     X  /  Y  /  Z"), ScaleFields);
	LocationFields[0]->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::LocationXCommitted);
	LocationFields[1]->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::LocationYCommitted);
	LocationFields[2]->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::LocationZCommitted);
	RotationFields[0]->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::RotationPitchCommitted);
	RotationFields[1]->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::RotationYawCommitted);
	RotationFields[2]->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::RotationRollCommitted);
	ScaleFields[0]->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::ScaleXCommitted);
	ScaleFields[1]->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::ScaleYCommitted);
	ScaleFields[2]->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::ScaleZCommitted);

	UHorizontalBox* ObjectActions = WidgetTree->ConstructWidget<UHorizontalBox>();
	if (UVerticalBoxSlot* ActionSlot = TransformPanel->AddChildToVerticalBox(ObjectActions))
	{
		ActionSlot->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 0.0f));
	}
#define TSAV_ADD_OBJECT_ACTION(Label, Handler) \
	do \
	{ \
		UButton* Button = CreateModeButton(*WidgetTree, FText::FromString(TEXT(Label))); \
		Button->OnClicked.AddDynamic(this, &UTSAVMainWidget::Handler); \
		AddCell(*ObjectActions,Button); \
	} while (false)
	TSAV_ADD_OBJECT_ACTION("Lock", ToggleLockedClicked);
	LockCaption=Cast<UTextBlock>(Cast<UButton>(ObjectActions->GetChildAt(0))->GetContent());
	TSAV_ADD_OBJECT_ACTION("Hide", ToggleVisibleClicked);
	HideCaption=Cast<UTextBlock>(Cast<UButton>(ObjectActions->GetChildAt(1))->GetContent());
	TSAV_ADD_OBJECT_ACTION("Delete", DeleteClicked);
	CastChecked<UButton>(ObjectActions->GetChildAt(2))->SetBackgroundColor(TSAVDialog::Danger);
#undef TSAV_ADD_OBJECT_ACTION

	TransformPanel->AddChildToVerticalBox(ActionButton(TEXT("Open asset editor"),ETSAVMenuAction::OpenInspector,true))->SetPadding(FMargin(0,12,0,5));
	TransformPanel->AddChildToVerticalBox(ActionButton(TEXT("Connect cables"),ETSAVMenuAction::CableTool));
	ContextToolPanel = WidgetTree->ConstructWidget<UVerticalBox>();
	if (UVerticalBoxSlot* ContextSlot = InspectorContent->AddChildToVerticalBox(ContextToolPanel))
	{
		ContextSlot->SetPadding(FMargin(0.0f, 14.0f, 0.0f, 12.0f));
	}

	UBorder* BottomBar = WidgetTree->ConstructWidget<UBorder>();
	BottomBar->SetBrushColor(ChromeColor);
	BottomBar->SetPadding(FMargin(12.0f, 5.0f));
	UHorizontalBox* BottomContent = WidgetTree->ConstructWidget<UHorizontalBox>();
	BottomBar->SetContent(BottomContent);
	AddCanvasPanel(*RootCanvas, *BottomBar, FAnchors(0.0f, 1.0f, 1.0f, 1.0f), FMargin(0.0f, -30.0f, 0.0f, 30.0f), FVector2D::ZeroVector, 10);

	ModeStatusText = CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "InitialStatus", "SELECT MODE"), 11, AccentColor);
	BottomContent->AddChildToHorizontalBox(ModeStatusText);
	ProjectStatusText = CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "StatusItems", "PROJECT: UNTITLED"), 10, MutedTextColor);
	if (UHorizontalBoxSlot* StatusSlot = BottomContent->AddChildToHorizontalBox(ProjectStatusText))
	{
		StatusSlot->SetPadding(FMargin(24.0f, 0.0f));
	}
	UndoStatusText = CreateText(*WidgetTree, FText::GetEmpty(), 10, MutedTextColor);
	if (UHorizontalBoxSlot* UndoSlot = BottomContent->AddChildToHorizontalBox(UndoStatusText))
	{
		UndoSlot->SetPadding(FMargin(24.0f, 0.0f));
	}

	ViewportHint = CreateText(
		*WidgetTree,
		NSLOCTEXT("TSAVPreVis", "ViewportHint", "Wheel zoom   |   Ctrl+0 reset lens   |   Middle drag pan   |   Alt+drag orbit   |   F focus"),
		11,
		MutedTextColor);
	ViewportHint->SetJustification(ETextJustify::Center);
	ViewportHint->SetVisibility(ESlateVisibility::HitTestInvisible);
	auto* TipBar=WidgetTree->ConstructWidget<UBorder>();
	TipBar->SetContent(ViewportHint);
	TipBar->SetBrushColor(FLinearColor(.01f,.018f,.032f,.88f));
	TipBar->SetPadding(FMargin(7,6));
	TipBar->SetVisibility(ESlateVisibility::HitTestInvisible);
	AddCanvasPanel(*RootCanvas, *TipBar, FAnchors(0.5f, 1.0f), FMargin(0.0f, -48.0f, 580.0f, 32.0f), FVector2D(0.5f, 1.0f), 2);

	auto* Legend=CreateWidget<UTSAVCableLegend>(GetOwningPlayer());
	if(Legend)
	{
		auto* LegendSlot=RootCanvas->AddChildToCanvas(Legend);
		LegendSlot->SetPosition(FVector2D(262,96));
		LegendSlot->SetAutoSize(true);
		LegendSlot->SetZOrder(7);
	}
	EditingWidgets={TopBar,LeftPanel,RightPanel,BottomBar,ViewBar,TipBar};
	if(Legend)EditingWidgets.Insert(Legend,0);
	ExitPresentation=ActionButton(TEXT("Return to design"),ETSAVMenuAction::Presentation);
	AddCanvasPanel(*RootCanvas,*ExitPresentation,FAnchors(1,0),FMargin(-174,12,160,36),FVector2D::ZeroVector,12);
	ExitPresentation->SetVisibility(ESlateVisibility::Collapsed);
	FixtureBrowserLayer = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("FixtureBrowserLayer"));
	AddCanvasPanel(*RootCanvas, *FixtureBrowserLayer, FAnchors(0.0f, 0.0f, 1.0f, 1.0f), FMargin(), FVector2D::ZeroVector, 100);

	UBorder* FixtureBrowserDimmer = WidgetTree->ConstructWidget<UBorder>();
	FixtureBrowserDimmer->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.78f));
	AddCanvasPanel(*FixtureBrowserLayer, *FixtureBrowserDimmer, FAnchors(0.0f, 0.0f, 1.0f, 1.0f), FMargin());

	UBorder* FixtureBrowserPanel = WidgetTree->ConstructWidget<UBorder>();
	FixtureBrowserPanel->SetBrushColor(FLinearColor(0.028f, 0.038f, 0.055f, 1.0f));
	FixtureBrowserPanel->SetPadding(FMargin(20.0f));
	AddCanvasPanel(*FixtureBrowserLayer, *FixtureBrowserPanel, FAnchors(0.5f, 0.5f), FMargin(0.0f, 0.0f, 780.0f, 680.0f), FVector2D(0.5f, 0.5f), 1);

	UVerticalBox* FixtureBrowserContent = WidgetTree->ConstructWidget<UVerticalBox>();
	FixtureBrowserPanel->SetContent(FixtureBrowserContent);
	FixtureBrowserContent->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "FixtureBrowserTitle", "Choose a light"), 18, AccentColor));
	UTextBlock* FixtureBrowserHelp = CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "FixtureBrowserHelp", "Search by brand, model or mode. Type Show pack for the new profiles or Accessory for non-lighting equipment. Fixtures get a free DMX address."), 11, MutedTextColor);
	FixtureBrowserHelp->SetAutoWrapText(true);
	if (UVerticalBoxSlot* HelpSlot = FixtureBrowserContent->AddChildToVerticalBox(FixtureBrowserHelp))
	{
		HelpSlot->SetPadding(FMargin(0.0f, 5.0f, 0.0f, 12.0f));
	}

	UEditableTextBox* FixtureSearch = CatalogSearch = CreateEditField(*WidgetTree, NSLOCTEXT("TSAVPreVis", "FixtureSearchHint", "Search manufacturer, fixture, mode, or revision…"));
	FixtureSearch->OnTextChanged.AddDynamic(this, &UTSAVMainWidget::HandleFixtureSearchChanged);
	FixtureBrowserContent->AddChildToVerticalBox(FixtureSearch);
	FixtureBrowserCountText = CreateText(*WidgetTree, FText::GetEmpty(), 10, MutedTextColor);
	if (UVerticalBoxSlot* CountSlot = FixtureBrowserContent->AddChildToVerticalBox(FixtureBrowserCountText))
	{
		CountSlot->SetPadding(FMargin(0.0f, 7.0f, 0.0f, 7.0f));
	}

	UScrollBox* FixtureBrowserScroll = LibraryScroll = WidgetTree->ConstructWidget<UScrollBox>();
	TSAVPanel::Scroll(*FixtureBrowserScroll);
	FixtureBrowserEntries = WidgetTree->ConstructWidget<UVerticalBox>();
	FixtureBrowserScroll->AddChild(FixtureBrowserEntries);
	if (UVerticalBoxSlot* ScrollSlot = FixtureBrowserContent->AddChildToVerticalBox(FixtureBrowserScroll))
	{
		ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	UButton* SharedButton = CreateModeButton(*WidgetTree,FText::FromString(TEXT("Import custom fixtures")));
	SharedButton->OnClicked.AddDynamic(this,&UTSAVMainWidget::ImportSharedFixtures);
	FixtureBrowserContent->AddChildToVerticalBox(SharedButton)->SetPadding(FMargin(0,8,0,0));
	UButton* CloseFixtureBrowser = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "FixtureBrowserClose", "CLOSE"));
	CloseFixtureBrowser->OnClicked.AddDynamic(this, &UTSAVMainWidget::CloseFixtureBrowserClicked);
	if (UVerticalBoxSlot* CloseSlot = FixtureBrowserContent->AddChildToVerticalBox(CloseFixtureBrowser))
	{
		CloseSlot->SetPadding(FMargin(0.0f, 12.0f, 0.0f, 0.0f));
	}
	FixtureBrowserLayer->SetVisibility(ESlateVisibility::Collapsed);
}

void UTSAVMainWidget::ToggleMenu(const ETSAVTopMenu Menu, const float LeftPosition)
{
	if (!MenuPopup || !MenuPopupEntries || !MenuPopupSlot)
	{
		return;
	}
	if (OpenMenu == Menu && MenuPopup->GetVisibility() == ESlateVisibility::Visible)
	{
		HideMenu();
		return;
	}

	HideMenu();
	OpenMenu = Menu;
	const int32 ActiveIndex=static_cast<int32>(Menu)-1;
	if (MenuAnchors.IsValidIndex(ActiveIndex))
		if(auto* Active=Cast<UButton>(MenuAnchors[ActiveIndex].Get())) TSAVPanel::Menu(*Active,true);
	MenuPopupEntries->ClearChildren();
	auto Bound=[](const TCHAR* Text,ETSAVViewerKey Id){
		return FText::FromString(FString(Text)+FTSAVViewerPreferences::Get().Label(Id));
	};
	const AActor* Selection = TSAVMainWidget::Private::GetSelectedActor(*this);
	const UTSAVCommandSubsystem* Commands = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;

	switch (Menu)
	{
	case ETSAVTopMenu::File:
		AddMenuEntry(FText::FromString(TEXT("Build a new event")),ETSAVMenuAction::GuidedEvent);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuNew", "Empty project"), ETSAVMenuAction::NewProject);
		AddMenuEntry(Bound(TEXT("Open project    Ctrl+"),ETSAVViewerKey::Open), ETSAVMenuAction::LoadProject);
		AddMenuEntry(Bound(TEXT("Save project    Ctrl+"),ETSAVViewerKey::Save), ETSAVMenuAction::SaveProject);
		AddMenuEntry(Bound(TEXT("Save as    Ctrl+Shift+"),ETSAVViewerKey::Save), ETSAVMenuAction::SaveAs);
		AddMenuEntry(FText::FromString(TEXT("Settings")),ETSAVMenuAction::Settings);
		AddMenuEntry(FText::FromString(TEXT("Quit")), ETSAVMenuAction::Quit);
		break;
	case ETSAVTopMenu::Edit:
		AddMenuEntry(Bound(TEXT("Undo    Ctrl+"),ETSAVViewerKey::Undo), ETSAVMenuAction::Undo, Commands && Commands->CanUndo());
		AddMenuEntry(Bound(TEXT("Redo    Ctrl+"),ETSAVViewerKey::Redo), ETSAVMenuAction::Redo, Commands && Commands->CanRedo());
		AddMenuEntry(Bound(TEXT("Duplicate selection    Ctrl+"),ETSAVViewerKey::Duplicate), ETSAVMenuAction::DuplicateSelection, Selection != nullptr);
		AddMenuEntry(Bound(TEXT("Delete selection    "),ETSAVViewerKey::DeleteObject), ETSAVMenuAction::DeleteSelection, Selection != nullptr);
		break;
	case ETSAVTopMenu::Build:
		AddMenuEntry(FText::FromString(TEXT("Edit show in builder")),ETSAVMenuAction::EditShow);
		AddMenuEntry(FText::FromString(TEXT("First event   /   500-seat walkthrough")),ETSAVMenuAction::FirstEvent66);
		AddMenuEntry(FText::FromString(TEXT("Quick tools window")),ETSAVMenuAction::QuickTools);
		AddMenuEntry(FText::FromString(TEXT("Route cables in 3D")),ETSAVMenuAction::CableTool);
		AddMenuEntry(FText::FromString(TEXT("Pipe and drape")),ETSAVMenuAction::AddDrape);
		AddMenuEntry(FText::FromString(TEXT("FOH desk and riser")),ETSAVMenuAction::AddFOH);
		AddMenuEntry(FText::FromString(TEXT("Open show planner")),ETSAVMenuAction::ShowPlanner);
		AddMenuEntry(FText::FromString(TEXT("Event calendar")),ETSAVMenuAction::EventCalendar);
		AddMenuEntry(FText::FromString(TEXT("Crew")),ETSAVMenuAction::CrewDesk);
		AddMenuEntry(FText::FromString(TEXT("Join crew server")),ETSAVMenuAction::JoinCrew);
		AddMenuEntry(FText::FromString(TEXT("Show inventory and conflicts")),ETSAVMenuAction::Warehouse);
		AddMenuEntry(FText::FromString(TEXT("Crew packets and labels")),ETSAVMenuAction::CrewPackets);
		AddMenuEntry(FText::FromString(TEXT("Design checks")),ETSAVMenuAction::DesignChecks);
		AddMenuEntry(FText::FromString(TEXT("Truck pack")),ETSAVMenuAction::TruckPack);
		AddMenuEntry(FText::FromString(TEXT("Show timeline   /   Blocking, audio, lights, video and MIDI")),ETSAVMenuAction::OpenTimeline);
		AddMenuEntry(FText::FromString(TEXT("Speakers, arrays and amps")),ETSAVMenuAction::AudioTool);
		AddMenuEntry(FText::FromString(TEXT("Screen and projector")),ETSAVMenuAction::ProjectionTool);
		AddMenuEntry(FText::FromString(TEXT("Import room model")),ETSAVMenuAction::ImportRoom);
		AddMenuEntry(FText::FromString(TEXT("Custom seating and furniture")),ETSAVMenuAction::CustomSeating);
		AddMenuEntry(FText::FromString(TEXT("Room surface bounds")),ETSAVMenuAction::RoomSurfaces,TSAVRoomBounds::Find(GetWorld(),true)!=nullptr);
		AddMenuEntry(FText::FromString(TEXT("Import stage asset")),ETSAVMenuAction::ImportStage);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuSceneBuilder", "Scenery and props"), ETSAVMenuAction::OpenSceneBuilder);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuVenueFloor", "Add venue floor"), ETSAVMenuAction::AddVenueFloor);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuStageDeck", "Configure stage decks"), ETSAVMenuAction::AddStageDeck);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuScenicCube", "Add scenic cube"), ETSAVMenuAction::AddScenicCube);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuTruss", "Global Truss F34 and motors"), ETSAVMenuAction::AddTrussSegment);
		break;
	case ETSAVTopMenu::LED:
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuLEDWall", "Open LED wall configurator"), ETSAVMenuAction::AddLEDWall);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuLEDPanel", "Add LED panel"), ETSAVMenuAction::AddLEDPanel);
		break;
	case ETSAVTopMenu::Lighting:
		TSAVLightingMenu::Entries([this](const FText& Label,ETSAVMenuAction Item){ AddMenuEntry(Label,Item); });
		break;
	case ETSAVTopMenu::Video:
		AddMenuEntry(FText::FromString(TEXT("Video switcher  /  Inputs and outputs")),ETSAVMenuAction::SelectSwitcher);
		AddMenuEntry(FText::FromString(TEXT("Multiview  /  Camera feeds")),ETSAVMenuAction::Multiview);
		AddMenuEntry(FText::FromString(TEXT("Camera control  /  Record moves")),ETSAVMenuAction::CameraControl);
		AddMenuEntry(FText::FromString(TEXT("Show timeline")),ETSAVMenuAction::OpenTimeline);
		AddMenuEntry(FText::FromString(TEXT("Screen and projector")),ETSAVMenuAction::ProjectionTool);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuVideoSwitcher", "Add video switcher"), ETSAVMenuAction::AddVideoSwitcher);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuVideoSurface", "Add video surface"), ETSAVMenuAction::AddVideoSurface);
		break;
	case ETSAVTopMenu::Camera:
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuCamera", "Add camera from current view"), ETSAVMenuAction::AddCamera);
		break;
	case ETSAVTopMenu::View:
		AddMenuEntry(FText::GetEmpty(),ETSAVMenuAction::CableOverlay);
		AddMenuEntry(FText::FromString(TEXT("Save view as PNG")),ETSAVMenuAction::ExportImage);
		AddMenuEntry(FText::FromString(TEXT("Open image folder")),ETSAVMenuAction::ImageFolder);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuSelectView", "Edit view"), ETSAVMenuAction::SelectView);
		AddMenuEntry(NSLOCTEXT("TSAVPreVis", "MenuWalkthrough", "Walkthrough view"), ETSAVMenuAction::WalkthroughView);
		AddMenuEntry(Bound(TEXT("Frame selection    "),ETSAVViewerKey::Frame), ETSAVMenuAction::FrameSelection, Selection != nullptr);
		AddMenuEntry(Bound(TEXT("Move tool    "),ETSAVViewerKey::Translate), ETSAVMenuAction::TranslateTool);
		AddMenuEntry(Bound(TEXT("Rotate tool    "),ETSAVViewerKey::Rotate), ETSAVMenuAction::RotateTool);
		AddMenuEntry(Bound(TEXT("Scale tool    "),ETSAVViewerKey::Scale), ETSAVMenuAction::ScaleTool);
		AddMenuEntry(Bound(TEXT("World / local    "),ETSAVViewerKey::Space), ETSAVMenuAction::ToggleCoordinateSpace);
		break;
	default:
		break;
	}

	MenuDismiss->SetVisibility(ESlateVisibility::Visible);
	MenuPopup->SetVisibility(ESlateVisibility::Visible);
	if(auto* Scroll=Cast<UScrollBox>(MenuPopup->GetContent())) Scroll->ScrollToStart();
	MenuPopup->ForceLayoutPrepass();
	LayoutMenu(LeftPosition);
}

void UTSAVMainWidget::LayoutMenu(float Left)
{
	// Measure the real row heights, including hotkeys and section breaks.
	// Keep the list scrollable on short windows and track the scaled toolbar.
	const FVector2D ViewSize=GetCachedGeometry().GetLocalSize();
	const FVector2D ContentSize=MenuPopupEntries->GetDesiredSize();
	const float Width=FMath::Min(FMath::Clamp(float(ContentSize.X)+28.f,248.f,414.f),FMath::Max(1.f,float(ViewSize.X)-8.f));
	const float Height=FMath::Min(float(ContentSize.Y)+14.f,FMath::Max(1.f,float(ViewSize.Y)-50.f));
	const int32 Index=static_cast<int32>(OpenMenu)-1;
	if(MenuAnchors.IsValidIndex(Index) && MenuAnchors[Index].IsValid())
	{
		const auto& Anchor=MenuAnchors[Index]->GetCachedGeometry();
		if(Anchor.GetLocalSize().X>0)
			Left=GetCachedGeometry().AbsoluteToLocal(Anchor.LocalToAbsolute(FVector2D::ZeroVector)).X;
	}
	Left=FMath::Clamp(Left,4.f,FMath::Max(4.f,float(ViewSize.X)-Width-4.f));
	const FMargin Bounds(Left,42.f,Width,Height);
	if(MenuPopupSlot->GetOffsets()!=Bounds) MenuPopupSlot->SetOffsets(Bounds);
}

void UTSAVMainWidget::HideMenu()
{
	const int32 Index=static_cast<int32>(OpenMenu)-1;
	if(MenuAnchors.IsValidIndex(Index))
		if(auto* Active=Cast<UButton>(MenuAnchors[Index].Get())) TSAVPanel::Menu(*Active,false);
	OpenMenu = ETSAVTopMenu::None;
	if(MenuDismiss) MenuDismiss->SetVisibility(ESlateVisibility::Collapsed);
	if (MenuPopup)
	{
		MenuPopup->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UTSAVMainWidget::AddMenuEntry(const FText& Label, const ETSAVMenuAction Action, const bool bEnabled)
{
	if (!MenuPopupEntries || !WidgetTree)
	{
		return;
	}
	UTSAVMenuButton* Button = WidgetTree->ConstructWidget<UTSAVMenuButton>();
	using namespace TSAVMainWidget::Private;
	// Preserve shortcut bindings while aligning the hints in one column.
	const FString Full=Label.ToString();
	FString Name,Hint;
	const bool bShortcut=Full.Split(TEXT("    "),&Name,&Hint);
	const bool bDescription=!bShortcut && Full.Split(TEXT("  /  "),&Name,&Hint);
	const FText Command=(bDescription||bShortcut)?FText::FromString(Name.TrimStartAndEnd()):Label;
	auto* Caption=CreateText(*WidgetTree,Command,11,bEnabled ? PrimaryTextColor : MutedTextColor);
	Caption->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	Caption->SetClipping(EWidgetClipping::ClipToBounds);
	if(bShortcut)
	{
		auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();
		auto* Title=Row->AddChildToHorizontalBox(Caption);
		Title->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Title->SetVerticalAlignment(VAlign_Center);
		auto* Key=CreateText(*WidgetTree,FText::FromString(Hint.TrimStartAndEnd()),10,MutedTextColor,false);
		auto* KeySlot=Row->AddChildToHorizontalBox(Key);
		KeySlot->SetPadding(FMargin(18,0,0,0));
		KeySlot->SetVerticalAlignment(VAlign_Center);
		Button->SetContent(Row);
	}
	else Button->SetContent(Caption);
	Button->SetToolTipText(Label);
	TSAVPanel::Button(*Button,ListColor,FMargin(10,7),HAlign_Fill);
	if(Action==ETSAVMenuAction::CableOverlay) UpdateCableToggle(*Button,*Caption,true);
	else TSAVPanel::Menu(*Button,false);
	Button->SetIsEnabled(bEnabled);
	Button->InitializeForAction(Action);
	Button->OnActionClicked.AddUniqueDynamic(this, &UTSAVMainWidget::HandleMenuActionClicked);
	if (UVerticalBoxSlot* MenuEntrySlot = MenuPopupEntries->AddChildToVerticalBox(Button))
	{
		const bool bGroup=Action==ETSAVMenuAction::Settings || Action==ETSAVMenuAction::DuplicateSelection ||
			Action==ETSAVMenuAction::ImportRoom || Action==ETSAVMenuAction::OpenSceneBuilder ||
			Action==ETSAVMenuAction::AddVideoSwitcher || Action==ETSAVMenuAction::OpenLightingShow ||
			Action==ETSAVMenuAction::AddDMXFixture || Action==ETSAVMenuAction::SelectView ||
			Action==ETSAVMenuAction::FrameSelection || Action==ETSAVMenuAction::ShowPlanner;
		MenuEntrySlot->SetPadding(FMargin(0,bGroup?6.f:1.f,0,1));
		MenuEntrySlot->SetHorizontalAlignment(HAlign_Fill);
	}
}

// Generated in the packaged app by Build/Test-TSAVPackage.ps1 -Render. Ignore
// stale rows when a new import changes the catalog order or the model IDs.
void UTSAVMainWidget::LoadFixturePreviews()
{
	if (!FixtureCatalog || FixtureSheets.Num() || !FApp::CanEverRender() || IsRunningDedicatedServer()) return;
	FString Directory=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("../FixtureReview"));
	if (!FFileHelper::LoadFileToStringArray(FixtureRows, *(Directory/TEXT("Fixtures.csv")))) return;
	const int32 Pages=FMath::DivideAndRoundUp(FixtureCatalog->Fixtures.Num(),64);
	for (int32 Page=0;Page<Pages;++Page)
	{
		const auto Path=Directory/FString::Printf(TEXT("Fixtures-%02d.png"),Page+1);
		UTexture2D* Sheet=FImageUtils::ImportFileAsTexture2D(Path);
		FixtureSheets.Add(Sheet && Sheet->GetSizeX()==1408 && Sheet->GetSizeY()==1408 ? Sheet : nullptr);
	}
	if (!FixtureSheets.Contains(nullptr))
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PREVIEWS_READY pages=%d rows=%d"),FixtureSheets.Num(),FixtureRows.Num()-1);
}

void UTSAVMainWidget::OpenFixtureBrowser()
{
	HideMenu();
	FixtureCatalog = Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad());
	if (!FixtureBrowserLayer || !FixtureBrowserEntries)
	{
		return;
	}

	LoadFixturePreviews();
	if(Workbench && FixtureBrowserLayer->GetParent())FixtureBrowserLayer->RemoveFromParent();
	FixtureBrowserLayer->SetVisibility(ESlateVisibility::Visible);
	bFloatingPicker=Workbench && Workbench->Panel(FixtureBrowserLayer,TEXT("Choose a light"));
	CatalogSearch->SetText(FText::GetEmpty());
	RefreshFixtureBrowser(FString());
	CatalogSearch->SetKeyboardFocus();
}

void UTSAVMainWidget::RefreshFixtureBrowser(const FString& SearchText)
{
	using namespace TSAVMainWidget::Private;
	if (!FixtureBrowserEntries || !FixtureBrowserCountText)
	{
		return;
	}

	FixtureBrowserEntries->ClearChildren();
	LibraryScroll->ScrollToStart();
	if (!FixtureCatalog)
	{
		FixtureBrowserCountText->SetText(NSLOCTEXT("TSAVPreVis", "FixtureCatalogMissing", "Fixture catalog is not available. In Unreal, run Tools > Build Complete GDTF Fixture Library, then package again."));
		return;
	}

	const FString Query = SearchText.TrimStartAndEnd().ToLower();
	TArray<FString> Terms;
	Query.ParseIntoArrayWS(Terms);
	int32 VisibleCount = 0;
	int32 LightCount = 0;
	for (int32 I=0;I<SharedFixtures.Num();++I)
	{
		const auto& Setup=*SharedFixtures[I];
		const auto* Model=FixtureCatalog->FindFixture(FName(*Setup.Definition));
		if (!Model || !Model->IsLightOption() || Model->GDTFModeName!=Setup.Mode) continue;
		++LightCount;
		const FString Title=FString::Printf(TEXT("Custom %d    %s    %s\n%s    /    %d SVG gobos    /    RGB gain %.0f, %.0f, %.0f%%"),I+1,
			*Model->Manufacturer.ToString(),*Model->DisplayName.ToString(),*Setup.Mode,Setup.Wheel.Num(),
			Setup.Gain.R*100,Setup.Gain.G*100,Setup.Gain.B*100);
		if (Terms.ContainsByPredicate([&](const FString& Term){return !Title.Contains(Term);})) continue;
		auto* Option=WidgetTree->ConstructWidget<UTSAVFixtureOptionButton>();
		Option->InitializeForDefinition(FName(*FString::Printf(TEXT("EPP.Shared.%d"),I)));
		Option->OnFixtureOptionClicked.AddDynamic(this,&UTSAVMainWidget::HandleFixtureOptionClicked);
		auto* Caption=CreateText(*WidgetTree,FText::FromString(Title),11,PrimaryTextColor);
		Caption->SetAutoWrapText(true);
		Option->SetContent(Caption);
		TSAVPanel::Button(*Option,FLinearColor(.025f,.14f,.18f),FMargin(12,8),HAlign_Fill);
		FixtureBrowserEntries->AddChildToVerticalBox(Option)->SetPadding(FMargin(0,2));
		++VisibleCount;
	}
	for (const FTSAVDMXFixtureDefinition& Definition : FixtureCatalog->Fixtures)
	{
		if (!Definition.IsLightOption() && Definition.ShowKind!=TEXT("Other")) continue;
		++LightCount;
		const TCHAR* Quality=Definition.ShowKind==TEXT("Other") ? (Definition.bReviewPatch?TEXT("Accessory / unpatched"):TEXT("Control or accessory / no beam")) :
			Definition.ShowKind==TEXT("Pixels") ? TEXT("Emissive pixels / no beam") :
			(Definition.bReviewPatch || Definition.bUsesInvalidProfileFallback || Definition.GDTFModeName==TEXT("TSAV Safe 9 Channel")) ?
			TEXT("Generic mode for preview only. Verify the DMX patch.") :
			Definition.bUsesPrimitiveFallback ? (Definition.bUsesEmbeddedModel ? TEXT("Mixed geometry") : TEXT("Simplified geometry")) : TEXT("Imported geometry");
		const FString Searchable = FString::Printf(
			TEXT("%s %s %s %s %s"),
			*Definition.Manufacturer.ToString(),
			*Definition.DisplayName.ToString(),
			*Definition.GDTFModeName,
			*Definition.Revision,
			*Definition.DefinitionId.ToString()).ToLower() + (Definition.SupplementSource.IsEmpty()?TEXT(" built-in"):TEXT(" imported new show pack ")+Definition.SupplementSource.ToLower());
		if (Terms.ContainsByPredicate([&](const FString& Term){ return !Searchable.Contains(Term) && !FString(Quality).Contains(Term,ESearchCase::IgnoreCase); }))
		{
			continue;
		}

		const FString Manufacturer = Definition.Manufacturer.IsEmpty() ? TEXT("Unknown manufacturer") : Definition.Manufacturer.ToString();
		const FText RowLabel = FText::FromString(FString::Printf(
			TEXT("%s  —  %s\n%s  •  %d ch  •  U%d.%03d  |  %s"),
			*Manufacturer,
			*Definition.DisplayName.ToString(),
			Definition.GDTFModeName.IsEmpty() ? TEXT("Default mode") : *Definition.GDTFModeName,
			Definition.ChannelSpan,
			Definition.Universe,
			Definition.Address, Quality));

		UTSAVFixtureOptionButton* Button = WidgetTree->ConstructWidget<UTSAVFixtureOptionButton>();
		Button->InitializeForDefinition(Definition.DefinitionId);
		Button->OnFixtureOptionClicked.AddDynamic(this, &UTSAVMainWidget::HandleFixtureOptionClicked);
		UTextBlock* RowText = CreateText(*WidgetTree, RowLabel, 11, PrimaryTextColor);
		RowText->SetAutoWrapText(true);
		const int32 Row = static_cast<int32>(&Definition - FixtureCatalog->Fixtures.GetData());
		const int32 SheetIndex = Row/64;
		const FString Prefix=FString::Printf(TEXT("%d,\"%s\","),Row+1,*Definition.DefinitionId.ToString());
		if (FixtureSheets.IsValidIndex(SheetIndex) && FixtureSheets[SheetIndex] &&
			FixtureRows.IsValidIndex(Row+1) && FixtureRows[Row+1].StartsWith(Prefix))
		{
			auto* Content=WidgetTree->ConstructWidget<UHorizontalBox>();
			auto* Image=WidgetTree->ConstructWidget<UImage>();
			FSlateBrush Thumbnail;
			Thumbnail.DrawAs=ESlateBrushDrawType::Image;
			Thumbnail.SetResourceObject(FixtureSheets[SheetIndex].Get());
			Thumbnail.SetImageSize(FVector2f(72,72));
			const FVector2f Origin((Row%8)*.125f, (Row%64/8)*.125f);
			Thumbnail.SetUVRegion(FBox2f(Origin+FVector2f(.001f),Origin+FVector2f(.124f)));
			Image->SetBrush(Thumbnail);
			Content->AddChildToHorizontalBox(Image)->SetPadding(FMargin(2,2,14,2));
			auto* LabelSlot=Content->AddChildToHorizontalBox(RowText);
			LabelSlot->SetVerticalAlignment(VAlign_Center);
			LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			Button->SetContent(Content);
		}
		else Button->SetContent(RowText);
		TSAVPanel::Button(*Button,ListColor,FMargin(8,4),HAlign_Fill);
		if (UVerticalBoxSlot* RowSlot = FixtureBrowserEntries->AddChildToVerticalBox(Button))
		{
			RowSlot->SetPadding(FMargin(0.0f, 2.0f));
		}
		++VisibleCount;
	}

	FixtureBrowserCountText->SetText(FText::Format(
		NSLOCTEXT("TSAVPreVis", "LightCatalogCount", "Showing {0} of {1} lights and accessories"),
		FText::AsNumber(VisibleCount),
		FText::AsNumber(LightCount)));
}

void UTSAVMainWidget::HandleFixtureSearchChanged(const FText& Text)
{
	RefreshFixtureBrowser(Text.ToString());
}

void UTSAVMainWidget::ImportSharedFixtures()
{
	if (!FixtureCatalog || !FixtureBrowserCountText) return;
	FString Path,Error;
	TArray<TSharedPtr<FTSAVFixturePreset>> Incoming;
	if (!FTSAVFixturePreset::Choose(Path,false,false,Error) || !FTSAVFixturePreset::Load(Path,Incoming,Error))
	{
		if (!Error.IsEmpty()) FixtureBrowserCountText->SetText(FText::FromString(Error));
		return;
	}
	const int32 Total=Incoming.Num();
	Incoming.RemoveAll([this](const auto& Item)
	{
		const auto* Model=FixtureCatalog->FindFixture(FName(*Item->Definition));
		return !Model || !Model->IsLightOption() || Model->GDTFModeName!=Item->Mode;
	});
	if (Incoming.IsEmpty())
	{
		FixtureBrowserCountText->SetText(FText::FromString(TEXT("No matching models and modes in this catalog. Import the original profile or use the same app version.")));
		return;
	}
	SharedFixtures=MoveTemp(Incoming);
	CatalogSearch->SetText(FText::FromString(TEXT("Custom")));
	RefreshFixtureBrowser(TEXT("Custom"));
	LibraryScroll->ScrollToStart();
	FixtureBrowserCountText->SetText(FText::FromString(FString::Printf(TEXT("Loaded %d of %d. Choose a custom fixture to place it at a free address."),SharedFixtures.Num(),Total)));
}

void UTSAVMainWidget::HandleFixtureOptionClicked(const FName DefinitionId)
{
	if (!FixtureCatalog)
	{
		return;
	}
	FString Id=DefinitionId.ToString();
	const FTSAVFixturePreset* Setup=nullptr;
	if (Id.RemoveFromStart(TEXT("EPP.Shared.")))
	{
		int32 I;
		if (!LexTryParseString(I,*Id) || !SharedFixtures.IsValidIndex(I)) return;
		Setup=SharedFixtures[I].Get();
	}
	const FTSAVDMXFixtureDefinition* Definition = FixtureCatalog->FindFixture(Setup ? FName(*Setup->Definition) : DefinitionId);
	if (!Definition || (!Definition->IsLightOption() && Definition->ShowKind!=TEXT("Other")))
	{
		return;
	}

	FString Error;
	auto* Fixture=PlaceFixture(*Definition,Error,0,0,Setup);
	if(!Fixture)
	{
		FixtureBrowserCountText->SetText(FText::FromString(Error));
		return;
	}
	CloseFixtureBrowserClicked();
	GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActor(Fixture);
	RefreshOutliner();
}

ATSAVDMXFixture* UTSAVMainWidget::PlaceFixture(const FTSAVDMXFixtureDefinition& Profile,
	FString& Error,int32 Universe,int32 Address,const FTSAVFixturePreset* Preset)
{
	// Patch commits the exact slot chosen by the operator. The ordinary
	// catalog auto-assigns the next gap using the loaded mode's actual span.
	const auto* Definition=&Profile;
	const bool bExact=Universe!=0;
	if(!bExact){Universe=Profile.Universe;Address=Profile.Address;}
	int32 FreeUniverse=Universe,FreeAddress=Address;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Fixture=GetWorld()->SpawnActor<ATSAVDMXFixture>(ATSAVDMXFixture::StaticClass(),MakePlacementTransform(FVector::OneVector,350.f),Params);
	auto* Patch=Fixture && Fixture->ApplyFixtureDefinition(*Definition,true) ? Fixture->GetFixturePatch() : nullptr;
	auto* History=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	const bool Accessory=Definition->ShowKind==TEXT("Other");
	const bool Unpatched=Accessory && Definition->bReviewPatch;
	if(!Patch || !History || (!Unpatched && (!History->FindFreePatch(GetWorld(),Patch->GetChannelSpan(),FreeUniverse,FreeAddress,Fixture) ||
		(bExact && (FreeUniverse!=Universe || FreeAddress!=Address)) ||
		!Fixture->SetIndividualPatchAddress(FreeUniverse,FreeAddress))))
	{
		if(Fixture) Fixture->Destroy();
		Error=TEXT("Could not create this model or find a free patch. Try another profile.");
		return nullptr;
	}
	auto* Object=UTSAVSceneObjectComponent::EnsureForActor(Fixture);
	if(Unpatched)Fixture->SetFixturePatch(nullptr);
	Object->ObjectType=Accessory?ETSAVObjectType::Scenic:ETSAVObjectType::Fixture;
	Object->DisplayName=Definition->DisplayName;
	if (Preset) Preset->Apply(*Fixture);
	if (!History->CommitSpawnedActor(Fixture,FText::FromString(Accessory?TEXT("Add accessory"):TEXT("Add light"))))
	{
		Fixture->Destroy();
		Error=TEXT("This fixture is too large for the selected room bounds.");
		return nullptr;
	}
#if WITH_EDITOR
	Fixture->SetActorLabel(Definition->DisplayName.ToString());
#endif
	return Fixture;
}

#if !UE_BUILD_SHIPPING
bool UTSAVMainWidget::ReviewLightPatch()
{
	return LightPatch.IsValid() && LightPatch->Review();
}
#endif

void UTSAVMainWidget::CloseFixtureBrowserClicked()
{
    if(bFloatingPicker&&Workbench&&Workbench->HasTool(FixtureBrowserLayer))Workbench->CloseTool(FixtureBrowserLayer);
	bFloatingPicker=false;
	if (FixtureBrowserLayer)
	{
		FixtureBrowserLayer->SetVisibility(ESlateVisibility::Collapsed);
	}
}

FTransform UTSAVMainWidget::MakePlacementTransform(const FVector& Scale, const float Distance) const
{
	if (const APlayerController* Controller = GetOwningPlayer())
	{
		if (const APlayerCameraManager* Camera = Controller->PlayerCameraManager)
		{
			const FRotator CameraRotation = Camera->GetCameraRotation();
			return FTransform(
				FRotator(0.0f, CameraRotation.Yaw + 180.0f, 0.0f),
				Camera->GetCameraLocation() + CameraRotation.Vector() * Distance,
				Scale);
		}
	}
	return FTransform(FRotator::ZeroRotator, FVector(0.0f, 0.0f, 100.0f), Scale);
}

AActor* UTSAVMainWidget::SpawnAndSelect(
	TSubclassOf<AActor> ActorClass,
	const FTransform& Transform,
	const FText& DisplayName,
	const ETSAVObjectType ObjectType)
{
	if (!GetGameInstance() || !GetWorld())
	{
		return nullptr;
	}
	AActor* Actor = GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->SpawnActorClass(
		GetWorld(), ActorClass, Transform, DisplayName, ObjectType);
	if (Actor && GetOwningLocalPlayer())
	{
		GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActor(Actor);
	}
	return Actor;
}

void UTSAVMainWidget::HandleMenuActionClicked(const ETSAVMenuAction Action)
{
	HideMenu();
	ExecuteMenuAction(Action);
}

void UTSAVMainWidget::ExecuteMenuAction(const ETSAVMenuAction Action)
{
	if (IsSettingsOpen()) return;
	// Never leave placement armed under a different editor or presentation.
	if (Action!=ETSAVMenuAction::CustomSeating && Action!=ETSAVMenuAction::Undo && Action!=ETSAVMenuAction::Redo &&
		Action!=ETSAVMenuAction::ToggleUnits && Action!=ETSAVMenuAction::Top && Action!=ETSAVMenuAction::Front &&
		Action!=ETSAVMenuAction::Angle && Action!=ETSAVMenuAction::FitAll && Action!=ETSAVMenuAction::Audience)
		FTSAVSeatingTool::Close(GetOwningPlayer());
	switch (Action)
	{
	case ETSAVMenuAction::FirstEvent66:
		TSAVFirstEvent66::Open(GetOwningPlayer());
		break;
	case ETSAVMenuAction::FindTool:
	case ETSAVMenuAction::FocusMarks:
	case ETSAVMenuAction::OutputReview:
		ShowProduction(Action);
		break;
	case ETSAVMenuAction::CrewDesk:
	case ETSAVMenuAction::JoinCrew:
		if (auto* P=GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>())
			ReportExport(P->OpenSchedule(false,Action==ETSAVMenuAction::JoinCrew?TEXT("join69"):TEXT("crew69")));
		break;
	case ETSAVMenuAction::EventCalendar:
	case ETSAVMenuAction::Warehouse:
		if (auto* P=GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>())
			ReportExport(P->OpenSchedule(Action==ETSAVMenuAction::Warehouse));
		break;
	case ETSAVMenuAction::TruckPack:
	case ETSAVMenuAction::CrewPackets:
	case ETSAVMenuAction::DesignChecks:
		if (auto* P=GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>())
			ReportExport(P->OpenPlanner(true,Action==ETSAVMenuAction::TruckPack?TEXT("truck"):
				Action==ETSAVMenuAction::CrewPackets?TEXT("crew"):TEXT("analysis")));
		break;
	case ETSAVMenuAction::Settings:
		ShowSettings();
		break;
	case ETSAVMenuAction::ToggleUnits:
        TSAVUnits::SetFeet(!TSAVUnits::Feet());
        break;
    case ETSAVMenuAction::QuickTools:
		if(Workbench)Workbench->Quick();
		break;
	case ETSAVMenuAction::OpenInspector:
	case ETSAVMenuAction::EditLight:
		HandleSelectionChanged(TSAVMainWidget::Private::GetSelectedActor(*this));
		break;
	case ETSAVMenuAction::CableMap:
		if(auto* P=GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>())ReportExport(P->OpenPlanner(true,TEXT("cable")));
		break;
	case ETSAVMenuAction::CableTool:
		if(auto* Tool=CreateWidget<UTSAVCableWidget>(GetOwningPlayer()))
		{
			Tool->Editing=TSAVMainWidget::Private::GetSelectedActor(*this);
			OpenTool(Tool);
		}
		break;
	case ETSAVMenuAction::AddDrape:
	case ETSAVMenuAction::EditDrape:
		if(auto* Tool=CreateWidget<UTSAVDrapeWidget>(GetOwningPlayer()))
		{
			if(Action==ETSAVMenuAction::EditDrape)
			{
				auto* Actor=TSAVMainWidget::Private::GetSelectedActor(*this);
				Tool->Editing=Cast<ATSAVDrape>(Actor);
				if(auto* Set=Cast<ATSAVEventScenery>(Actor);Set && Set->GetSettings().Kind==ETSAVEventPiece::Backdrop) Tool->Legacy=Set;
			}
			Tool->Placement=MakePlacementTransform().GetLocation();Tool->Placement.Z=0;
			OpenTool(Tool);
		}
		break;
	case ETSAVMenuAction::EditCameraRiser:
		if(auto* Tool=CreateWidget<UTSAVCameraRiserWidget>(GetOwningPlayer()))
		{
			Tool->Editing=Cast<ATSAVEventScenery>(TSAVMainWidget::Private::GetSelectedActor(*this));
			OpenTool(Tool);
		}
		break;
	case ETSAVMenuAction::AddFOH:
	case ETSAVMenuAction::EditFOH:
		if(auto* Tool=CreateWidget<UTSAVFOHWidget>(GetOwningPlayer()))
		{
			if(Action==ETSAVMenuAction::EditFOH)Tool->Editing=Cast<ATSAVEventScenery>(TSAVMainWidget::Private::GetSelectedActor(*this));
			Tool->Placement=MakePlacementTransform().GetLocation();Tool->Placement.Z=0;
			OpenTool(Tool);
		}
		break;
	case ETSAVMenuAction::ExportLightPatch:
		if(auto* PC=Cast<ATSAVPlayerController>(GetOwningPlayer())) ReportExport(PC->ExportLightingPatch());
		break;
	case ETSAVMenuAction::PowerPlan:
	case ETSAVMenuAction::RigPlan:
	case ETSAVMenuAction::CoveragePlan:
	case ETSAVMenuAction::LoadPlan:
	case ETSAVMenuAction::StockPlan:
		if (auto* Planner=GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>())
			ReportExport(Planner->OpenPlanner(true, Action==ETSAVMenuAction::PowerPlan?TEXT("power"):
				Action==ETSAVMenuAction::RigPlan?TEXT("rigging"):Action==ETSAVMenuAction::CoveragePlan?TEXT("coverage"):Action==ETSAVMenuAction::LoadPlan?TEXT("pa"):TEXT("inventory")));
		break;
	case ETSAVMenuAction::ShowPlanner:
	case ETSAVMenuAction::CableOverlay:
		if (auto* Planner=GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>())
		{
			ReportExport(Action==ETSAVMenuAction::ShowPlanner ? Planner->OpenPlanner() : Planner->ToggleOverlay());
			if(Action==ETSAVMenuAction::CableOverlay && CableToggle && CableCaption)
				UpdateCableToggle(*CableToggle,*CableCaption,false);
		}
		break;
	case ETSAVMenuAction::ProjectionTool:
	case ETSAVMenuAction::AudioTool:
		if(auto* Tool=CreateWidget<UTSAVEquipmentWidget>(GetOwningPlayer()))
		{
			Tool->bProjection = Action==ETSAVMenuAction::ProjectionTool;
			Tool->Editing = TSAVMainWidget::Private::GetSelectedActor(*this);
			Tool->Placement = MakePlacementTransform().GetLocation();
			OpenTool(Tool);
		}
		break;
	case ETSAVMenuAction::NewProject: NewProjectClicked(); break;
	case ETSAVMenuAction::CustomSeating: FTSAVSeatingTool::Open(GetOwningPlayer()); break;
	case ETSAVMenuAction::EditShow: ShowEventSetup(); break;
	case ETSAVMenuAction::GuidedEvent:
	{
		bool bEmpty=true;
		for(TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			if(It->FindComponentByClass<UTSAVSceneObjectComponent>()) { bEmpty=false; break; }
		}
		if(bEmpty && !GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>()->IsDirty()) ShowEventSetup();
		else UTSAVProjectBrowserWidget::Open(GetOwningPlayer(),ETSAVProjectAction::New,
			FSimpleDelegate::CreateUObject(this,&UTSAVMainWidget::ShowEventSetup));
		break;
	}
	case ETSAVMenuAction::SaveAs: UTSAVProjectBrowserWidget::Open(GetOwningPlayer(),ETSAVProjectAction::SaveAs); break;
	case ETSAVMenuAction::Quit: UTSAVProjectBrowserWidget::Open(GetOwningPlayer(),ETSAVProjectAction::Quit); break;
	case ETSAVMenuAction::Presentation: SetPresentation(!bPresenting); break;
	case ETSAVMenuAction::Angle:
	case ETSAVMenuAction::Front:
	case ETSAVMenuAction::Audience:
	case ETSAVMenuAction::Top:
	case ETSAVMenuAction::FitAll:
		if(auto* Player=Cast<ATSAVPlayerController>(GetOwningPlayer()))
		{
			SetAppMode(ETSAVAppMode::Select);
			if(Action==ETSAVMenuAction::Angle) Player->ViewAngle();
			else if(Action==ETSAVMenuAction::Front) Player->ViewFront();
			else if(Action==ETSAVMenuAction::Audience) Player->ViewAudience();
			else if(Action==ETSAVMenuAction::Top) Player->ViewTop();
			else Player->FrameAll();
		}
		break;
	case ETSAVMenuAction::LightApply:
	case ETSAVMenuAction::LightBlue:
	case ETSAVMenuAction::LightWhite:
	case ETSAVMenuAction::LightWarm:
	case ETSAVMenuAction::LightOff:
	case ETSAVMenuAction::LightOn: EditFixture(Action); break;
	case ETSAVMenuAction::SelectScreen:
	case ETSAVMenuAction::SelectCamera:
	case ETSAVMenuAction::SelectLights:
	case ETSAVMenuAction::FocusStage:
		for(TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			auto* Object=It->FindComponentByClass<UTSAVSceneObjectComponent>();
			if(!Object) continue;
			if((Action==ETSAVMenuAction::SelectScreen && It->IsA<ATSAVLEDWall>()) ||
				(Action==ETSAVMenuAction::SelectCamera && It->IsA<ATSAVCameraActor>()) ||
				(Action==ETSAVMenuAction::SelectLights && It->IsA<ATSAVDMXFixture>()) ||
				(Action==ETSAVMenuAction::FocusStage && Object->ObjectType==ETSAVObjectType::Stage))
			{
				HandleOutlinerActorClicked(*It);
				if(Action==ETSAVMenuAction::FocusStage) ExecuteMenuAction(ETSAVMenuAction::FrameSelection);
				break;
			}
		}
		break;
	case ETSAVMenuAction::SaveProject: SaveProjectClicked(); break;
	case ETSAVMenuAction::LoadProject: LoadProjectClicked(); break;
	case ETSAVMenuAction::Undo: UndoClicked(); break;
	case ETSAVMenuAction::Redo: RedoClicked(); break;
	case ETSAVMenuAction::DuplicateSelection: DuplicateClicked(); break;
	case ETSAVMenuAction::DeleteSelection: DeleteClicked(); break;
	case ETSAVMenuAction::AddVenueFloor:
		SetAppMode(ETSAVAppMode::Venue);
		SpawnAndSelect(ATSAVSceneObjectActor::StaticClass(), FTransform(FRotator::ZeroRotator,FVector(0,0,-4),FVector(10,10,.1)),
			NSLOCTEXT("TSAVPreVis", "NewVenueFloor", "Venue Floor"), ETSAVObjectType::Venue);
		break;
	case ETSAVMenuAction::RoomSurfaces:
	{
		auto* Room=Cast<ATSAVModel>(TSAVMainWidget::Private::GetSelectedActor(*this));
		if(!Room || Room->GetSpec().bStage) Room=TSAVRoomBounds::Find(GetWorld(),true);
		if (!Room) { ReportExport(TEXT("Import a room model first."));break; }
		// Surface edits keep a locked venue's transform, scale and source untouched.
		auto Draft=Room->GetSpec();
		if (TSAVRoomPicker::Open(TakeWidget(),Draft) && IsValid(Room))
		{
			FString Message;
			TSAVRoomBounds::Commit(*Room,Draft,false,Message);
			ReportExport(Message);
			UpdateInspector(TSAVMainWidget::Private::GetSelectedActor(*this));
		}
		break;
	}
	case ETSAVMenuAction::ImportRoom:
	case ETSAVMenuAction::ImportStage:
	case ETSAVMenuAction::EditModel:
		if(auto* Tool=CreateWidget<UTSAVModelWidget>(GetOwningPlayer()))
		{
			auto* Model=Action==ETSAVMenuAction::EditModel?Cast<ATSAVModel>(TSAVMainWidget::Private::GetSelectedActor(*this)):nullptr;
			Tool->bStage=Model?Model->GetSpec().bStage:Action==ETSAVMenuAction::ImportStage;
			Tool->Editing=Model;
			Tool->Placement=Tool->bStage?MakePlacementTransform().GetLocation():FVector::ZeroVector;
			OpenTool(Tool);
		}
		break;
	case ETSAVMenuAction::EditStage:
	case ETSAVMenuAction::AddStageDeck:
		if(auto* Tool=CreateWidget<UTSAVStageWidget>(GetOwningPlayer()))
		{
			if(Action==ETSAVMenuAction::EditStage) Tool->Editing=Cast<ATSAVStage>(TSAVMainWidget::Private::GetSelectedActor(*this));
			Tool->Placement=MakePlacementTransform().GetLocation();
			Tool->Placement.Z=0;
			OpenTool(Tool);
		}
		break;
	case ETSAVMenuAction::AddScenicCube:
		AddCubeClicked();
		break;
	case ETSAVMenuAction::EditF34:
	case ETSAVMenuAction::AddTrussSegment:
		if(auto* Tool=CreateWidget<UTSAVF34Widget>(GetOwningPlayer()))
		{
			if(Action==ETSAVMenuAction::EditF34) Tool->Editing=Cast<ATSAVF34Rig>(TSAVMainWidget::Private::GetSelectedActor(*this));
			Tool->Placement=MakePlacementTransform().GetLocation();
			OpenTool(Tool);
		}
		break;
	case ETSAVMenuAction::OpenSceneBuilder:
		if (auto* Builder=CreateWidget<UTSAVSceneBuilderWidget>(GetOwningPlayer())) OpenTool(Builder);
		break;
	case ETSAVMenuAction::OpenLaserPreview:
		if (auto* Laser=CreateWidget<UTSAVLaserWidget>(GetOwningPlayer())) OpenTool(Laser);
		break;
	case ETSAVMenuAction::OpenRigTools:
		if (auto* Rig=CreateWidget<UTSAVRigWidget>(GetOwningPlayer())) OpenTool(Rig);
		break;
	case ETSAVMenuAction::ArtNetOutput:
        TSAVArtNet::OpenPanel(GetWorld());
        break;
    case ETSAVMenuAction::ArtNetDark:
        if(auto* Out=GetWorld()->GetSubsystem<UTSAVArtNetOutput>()) Out->SetDark(true);
        break;
    case ETSAVMenuAction::OpenDMXConnections:
		if (auto* Network=CreateWidget<UTSAVDMXNetworkWidget>(GetOwningPlayer())) OpenTool(Network);
		break;
	case ETSAVMenuAction::AddLEDWall:
	{
		SetAppMode(ETSAVAppMode::LED);
		ATSAVLEDWall* Wall = Cast<ATSAVLEDWall>(TSAVMainWidget::Private::GetSelectedActor(*this));
		if (GetOwningPlayer())
		{
			if (!LEDWallConfiguratorScreen)
			{
				LEDWallConfiguratorScreen = CreateWidget<UTSAVLEDWallConfiguratorWidget>(GetOwningPlayer());
			}
			LEDWallConfiguratorScreen->OpenForWall(Wall);
			if (!LEDWallConfiguratorScreen->IsInViewport())
			{
				OpenTool(LEDWallConfiguratorScreen);
				LEDWallConfiguratorScreen->OpenForWall(Wall);
			}
		}
		break;
	}
	case ETSAVMenuAction::AddLEDPanel:
		SetAppMode(ETSAVAppMode::LED);
		SpawnAndSelect(ATSAVLEDPanel::StaticClass(), MakePlacementTransform(),
			NSLOCTEXT("TSAVPreVis", "NewLEDPanel", "LED Panel"), ETSAVObjectType::LED);
		break;
	case ETSAVMenuAction::AddDMXFixture:
		SetAppMode(ETSAVAppMode::Lighting);
		OpenFixtureBrowser();
		break;
	case ETSAVMenuAction::OpenLightConsole:
	{
		SetAppMode(ETSAVAppMode::Lighting);
		if(!LightDesk.IsValid() || !(LightDesk->IsInViewport() || (Workbench && Workbench->HasTool(LightDesk.Get()))))
			LightDesk=CreateWidget<UTSAVLightConsoleWidget>(GetOwningPlayer());
		if(auto* Desk=LightDesk.Get())
		{
			Desk->LightingHost=this;
			if(!Desk->IsInViewport())OpenTool(Desk);
		}
		break;
	}
	case ETSAVMenuAction::OpenLightPatch:
	{
		SetAppMode(ETSAVAppMode::Lighting);
		if(!LightPatch.IsValid() || !(LightPatch->IsInViewport() || (Workbench && Workbench->HasTool(LightPatch.Get()))))
			LightPatch=CreateWidget<UTSAVLightPatchWidget>(GetOwningPlayer());
		if(auto* Patch=LightPatch.Get())
		{
			Patch->Host=this;
			if(!Patch->IsInViewport())OpenTool(Patch);
			Patch->UseConsoleSelection();
		}
		break;
	}
	case ETSAVMenuAction::OpenTimeline:
		if (auto* Tool=CreateWidget<UTSAVTimelineWidget>(GetOwningPlayer())) OpenTool(Tool);
		break;
	case ETSAVMenuAction::OpenLightingShow:
		SetAppMode(ETSAVAppMode::Lighting);
		if (UTSAVLightingShowWidget* Console = CreateWidget<UTSAVLightingShowWidget>(GetOwningPlayer())) OpenTool(Console);
		break;
	case ETSAVMenuAction::AddPointLight:
		SetAppMode(ETSAVAppMode::Lighting);
		SpawnAndSelect(ATSAVBasicPoint::StaticClass(), MakePlacementTransform(FVector::OneVector, 350.0f),
			NSLOCTEXT("TSAVPreVis", "NewPointLight", "Point Light"), ETSAVObjectType::Fixture);
		break;
	case ETSAVMenuAction::AddSpotLight:
		SetAppMode(ETSAVAppMode::Lighting);
		SpawnAndSelect(ATSAVBasicSpot::StaticClass(), MakePlacementTransform(FVector::OneVector, 350.0f),
			NSLOCTEXT("TSAVPreVis", "NewSpotLight", "Spot Light"), ETSAVObjectType::Fixture);
		break;
	case ETSAVMenuAction::AddRectLight:
		SetAppMode(ETSAVAppMode::Lighting);
		SpawnAndSelect(ATSAVBasicRect::StaticClass(), MakePlacementTransform(FVector::OneVector, 350.0f),
			NSLOCTEXT("TSAVPreVis", "NewRectLight", "Rect Light"), ETSAVObjectType::Fixture);
		break;
	case ETSAVMenuAction::AddVideoSurface:
		SetAppMode(ETSAVAppMode::Video);
		SpawnAndSelect(ATSAVLEDPanel::StaticClass(), MakePlacementTransform(FVector(4.0f, 1.0f, 2.25f)),
			NSLOCTEXT("TSAVPreVis", "NewVideoSurface", "Video Surface"), ETSAVObjectType::Video);
		break;
	case ETSAVMenuAction::SelectSwitcher:
	case ETSAVMenuAction::Multiview:
	case ETSAVMenuAction::CameraControl:
	case ETSAVMenuAction::AddVideoSwitcher:
	{
		SetAppMode(ETSAVAppMode::Video);
		// Quick Tools opens the existing router driving the show. Only the
		// explicit Add command requests an additional desk.
		auto* Selected = TSAVMainWidget::Private::GetSelectedActor(*this);
		auto* Router = Action != ETSAVMenuAction::AddVideoSwitcher ? UTSAVSwitcherWidget::FindRouter(GetWorld(),Selected) : nullptr;
		if (!Router)
		{
			const auto Placement = UTSAVSwitcherWidget::DeskPlacement(GetWorld(),MakePlacementTransform(FVector::OneVector,350.0f));
			Router = Cast<ATSAVVideoSwitcher>(SpawnAndSelect(ATSAVVideoSwitcher::StaticClass(), Placement,
				NSLOCTEXT("TSAVPreVis", "NewVideoSwitcher", "Video Switcher"), ETSAVObjectType::Video));
		}
		OpenVideoPanel(Router,Action);
		break;
	}
	case ETSAVMenuAction::AddCamera:
	{
		SetAppMode(ETSAVAppMode::Camera);
		FTransform CameraTransform = FTransform::Identity;
		if (const APlayerController* Controller = GetOwningPlayer())
		{
			if (const APlayerCameraManager* Camera = Controller->PlayerCameraManager)
			{
				CameraTransform = FTransform(Camera->GetCameraRotation(), Camera->GetCameraLocation());
			}
		}
		int32 CameraNumber = 1;
		if (GetWorld())
		{
			for (TActorIterator<ATSAVCameraActor> It(GetWorld()); It; ++It) { ++CameraNumber; }
		}
		const FText CameraName = FText::Format(NSLOCTEXT("TSAVPreVis", "NewCameraNumbered", "CAM {0}"), FText::AsNumber(CameraNumber));
		SpawnAndSelect(ATSAVCameraActor::StaticClass(), CameraTransform, CameraName, ETSAVObjectType::Camera);
		break;
	}
	case ETSAVMenuAction::SelectView: SetAppMode(ETSAVAppMode::Select); break;
	case ETSAVMenuAction::WalkthroughView: SetAppMode(ETSAVAppMode::Walkthrough); break;
	case ETSAVMenuAction::TranslateTool:
		if (ATSAVPlayerController* Controller = Cast<ATSAVPlayerController>(GetOwningPlayer())) { Controller->SetTransformTool(ETSAVTransformMode::Translate); }
		break;
	case ETSAVMenuAction::RotateTool:
		if (ATSAVPlayerController* Controller = Cast<ATSAVPlayerController>(GetOwningPlayer())) { Controller->SetTransformTool(ETSAVTransformMode::Rotate); }
		break;
	case ETSAVMenuAction::ScaleTool:
		if (ATSAVPlayerController* Controller = Cast<ATSAVPlayerController>(GetOwningPlayer())) { Controller->SetTransformTool(ETSAVTransformMode::Scale); }
		break;
	case ETSAVMenuAction::ToggleCoordinateSpace:
		if (ATSAVPlayerController* Controller = Cast<ATSAVPlayerController>(GetOwningPlayer())) { Controller->ToggleTransformCoordinateSpace(); }
		break;
	case ETSAVMenuAction::ImageFolder:
	case ETSAVMenuAction::ExportImage:
	{
		const FString Directory=UTSAVProjectSubsystem::GetProjectsDirectory()/TEXT("Images");
		if (!IFileManager::Get().MakeDirectory(*Directory,true))
		{
			ReportExport(TEXT("Could not create the image folder. Check folder permissions."));
			break;
		}
		if(Action==ETSAVMenuAction::ImageFolder)
		{
			FPlatformProcess::ExploreFolder(*Directory);
			break;
		}
		if(!PendingImage.IsEmpty() || FScreenshotRequest::IsScreenshotRequested()) break;
		const auto* Project=GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
		const FString Base=FPaths::MakeValidFileName(Project->GetProjectName()).Left(48);
		PendingImage=Directory/(Base+TEXT("-")+FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S-%s"))+TEXT(".png"));
		if(GetOwningLocalPlayer()) GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>()->ClearSelection();
		FScreenshotRequest::OnScreenshotRequestProcessed().AddUObject(this,&UTSAVMainWidget::FinishExport);
		FScreenshotRequest::RequestScreenshot(PendingImage,false,false,false,FIntRect(),true);
		break;
	}
	case ETSAVMenuAction::HouseBright:
	case ETSAVMenuAction::HouseDim:
		if(auto* Grid=GetWorld()->GetSubsystem<UTSAVHouseLights>(); Grid && Grid->IsActive())
		{
			auto Next=Grid->GetSettings();
			Next.bBlackout=false;
			Next.Master=Action==ETSAVMenuAction::HouseDim ? .08f : 1.f;
			Grid->SetSettings(Next);
			break;
		}
		for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
		{
			const bool bKey = It->ActorHasTag(TEXT("TSAVHouseKey"));
			if (!bKey && !It->ActorHasTag(TEXT("TSAVHouseFill"))) continue;
			It->GetLightComponent()->SetIntensity((bKey ? 135.f : 82.f) * (Action==ETSAVMenuAction::HouseDim ? .08f : 1.f));
		}
		break;
	case ETSAVMenuAction::FrameSelection:
		if (ATSAVPlayerController* Controller = Cast<ATSAVPlayerController>(GetOwningPlayer())) { Controller->FrameSelection(); }
		break;
	}
}

void UTSAVMainWidget::FileMenuClicked() { ToggleMenu(ETSAVTopMenu::File, 158.0f); }
void UTSAVMainWidget::EditMenuClicked() { ToggleMenu(ETSAVTopMenu::Edit, 205.0f); }
void UTSAVMainWidget::BuildMenuClicked() { ToggleMenu(ETSAVTopMenu::Build, 252.0f); }
void UTSAVMainWidget::LEDMenuClicked() { ToggleMenu(ETSAVTopMenu::LED, 306.0f); }
void UTSAVMainWidget::LightingMenuClicked() { ToggleMenu(ETSAVTopMenu::Lighting, 350.0f); }
void UTSAVMainWidget::VideoMenuClicked() { ToggleMenu(ETSAVTopMenu::Video, 420.0f); }
void UTSAVMainWidget::CameraMenuClicked() { ToggleMenu(ETSAVTopMenu::Camera, 474.0f); }
void UTSAVMainWidget::ViewMenuClicked() { ToggleMenu(ETSAVTopMenu::View, 542.0f); }

void UTSAVMainWidget::SetAppMode(const ETSAVAppMode NewMode)
{
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UTSAVModeSubsystem* ModeSubsystem = GameInstance->GetSubsystem<UTSAVModeSubsystem>())
		{
			ModeSubsystem->SetMode(NewMode);
		}
	}
}

void UTSAVMainWidget::UpdateInspector(AActor* SelectedActor)
{
	if (!OutlinerSelectionText || !InspectorBodyText)
	{
		return;
	}

	if (ContextActor!=SelectedActor && DetailsScroll) DetailsScroll->ScrollToStart();
	const bool bHasActor=IsValid(SelectedActor);
	TransformPanel->SetVisibility(bHasActor?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
	WelcomeTools->SetVisibility(bHasActor?ESlateVisibility::Collapsed:ESlateVisibility::Visible);
	if (!bHasActor)
	{
		ContextActor = nullptr;
		BuildContextTools(nullptr);
		OutlinerSelectionText->SetText(NSLOCTEXT("TSAVPreVis", "NothingSelected", "No object selected"));
		OutlinerSelectionText->SetToolTipText(FText::GetEmpty());
		InspectorBodyText->SetText(NSLOCTEXT("TSAVPreVis", "InspectorEmpty", "Select an object in the room or the list to edit its properties."));
		if (NameField) { NameField->SetText(FText::GetEmpty()); NameField->SetIsEnabled(false); }
		for (UEditableTextBox* Field : LocationFields) { if (Field) { Field->SetText(FText::GetEmpty()); Field->SetIsEnabled(false); } }
		for (UEditableTextBox* Field : RotationFields) { if (Field) { Field->SetText(FText::GetEmpty()); Field->SetIsEnabled(false); } }
		for (UEditableTextBox* Field : ScaleFields) { if (Field) { Field->SetText(FText::GetEmpty()); Field->SetIsEnabled(false); } }
		return;
	}
	if (ContextActor != SelectedActor)
	{
		ContextActor = SelectedActor;
		BuildContextTools(SelectedActor);
	}

	FText DisplayName = FText::FromString(SelectedActor->GetName());
	bool bLocked=false;
	if (const UTSAVSceneObjectComponent* SceneObject = SelectedActor->FindComponentByClass<UTSAVSceneObjectComponent>())
	{
		if (!SceneObject->DisplayName.IsEmpty())
		{
			DisplayName = SceneObject->DisplayName;
		}
		bLocked=SceneObject->bLocked;
		LockCaption->SetText(FText::FromString(bLocked?TEXT("Unlock"):TEXT("Lock")));
		HideCaption->SetText(FText::FromString(SceneObject->bVisible?TEXT("Hide"):TEXT("Show")));
	}

	OutlinerSelectionText->SetText(DisplayName);
	OutlinerSelectionText->SetToolTipText(DisplayName);
	const FTransform Transform = SelectedActor->GetActorTransform();
	const FVector Location = Transform.GetLocation()/TSAVUnits::ToCm(1.);
	const FRotator Rotation = Transform.Rotator();
	const FVector Scale = Transform.GetScale3D();
	InspectorBodyText->SetText(FText::FromString(bLocked
		? TEXT("Locked. Choose Unlock to make changes.")
		: TEXT("Drag the handles or enter values below.")));
	if (NameField)
	{
		NameField->SetIsEnabled(!bLocked);
		NameField->SetText(DisplayName);
	}
	const FVector Values[] = { Location, FVector(Rotation.Pitch, Rotation.Yaw, Rotation.Roll), Scale };
	TArray<TObjectPtr<UEditableTextBox>>* Groups[] = { &LocationFields, &RotationFields, &ScaleFields };
	for (int32 GroupIndex = 0; GroupIndex < 3; ++GroupIndex)
	{
		for (int32 AxisIndex = 0; AxisIndex < 3; ++AxisIndex)
		{
			if (UEditableTextBox* Field = (*Groups[GroupIndex])[AxisIndex])
			{
				Field->SetIsEnabled(!bLocked);
				Field->SetText(FText::FromString(TSAVUnits::Number(Values[GroupIndex][AxisIndex],GroupIndex==0?5:3)));
			}
		}
	}
}

void UTSAVMainWidget::CommitContextState(AActor* Actor, const FString& BeforeState, const FText& Description)
{
	if (Actor && GetGameInstance())
	{
		GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->CommitAppliedActorState(Actor, BeforeState, Description);
	}
}

void UTSAVMainWidget::BuildContextTools(AActor* SelectedActor)
{
	using namespace TSAVMainWidget::Private;
	if (!ContextToolPanel || !WidgetTree)
	{
		return;
	}
	ContextToolPanel->ClearChildren();
	// Apply the same rhythm to every selection, including the short-circuit
	// paths for video routes and LED walls. A label stays close to its field.
	ON_SCOPE_EXIT
	{
		for(auto* Child : ContextToolPanel->GetAllChildren())
		{
			if(auto* Label=Cast<UTextBlock>(Child)) Label->SetAutoWrapText(true);
			if(auto* Combo=Cast<UComboBoxString>(Child)) TSAVPanel::Combo(*Combo);
			if(auto* Row=Cast<UVerticalBoxSlot>(Child->Slot); Row && Row->GetPadding()==FMargin(0))
			{
				Row->SetPadding(Child->IsA<UTextBlock>() ? FMargin(0,6,0,3) : FMargin(0,2,0,3));
			}
		}
	};
	ContextSwitcher = Cast<ATSAVVideoSwitcher>(SelectedActor);
	ContextMediaSurface = Cast<ATSAVMediaSurfaceActor>(SelectedActor);
	ContextLEDWall = Cast<ATSAVLEDWall>(SelectedActor);
	ContextCamera = Cast<ATSAVCameraActor>(SelectedActor);
	SwitcherInputNameField = nullptr;
	SwitcherInputUrlField = nullptr;
	LEDWallFields.Reset();
	LEDPanelColumnField = nullptr;
	LEDPanelRowField = nullptr;
	LEDPanelStyleCombo = nullptr;
	LEDLinkPatternCombo = nullptr;
	LEDSubpixelCombo = nullptr;
	CameraTypeCombo = nullptr;
	CameraLensCombo = nullptr;
	CameraFocalLengthField = nullptr;
	CameraApertureField = nullptr;
	CameraFocusField = nullptr;
	CameraViscaIpField = nullptr;
	CameraViscaPortField = nullptr;
	CameraPanField = nullptr;
	CameraTiltField = nullptr;
	CameraZoomField = nullptr;

	LightFields.Reset();
	FixtureNote=nullptr;
	if(auto* Light=Cast<ATSAVDMXFixture>(SelectedActor); Light && !Light->IsShowAccessory()) AddFixtureControls(Light);
	if(Cast<ATSAVDrape>(SelectedActor))
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Edit pipe and drape"),ETSAVMenuAction::EditDrape,true));
	if(auto* Piece=Cast<ATSAVEventScenery>(SelectedActor))
	{
		if(Piece->GetSettings().Kind==ETSAVEventPiece::CameraRiser || Piece->GetSettings().Kind==ETSAVEventPiece::OperatorDeck)
			ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Configure camera riser"),ETSAVMenuAction::EditCameraRiser,true));
		if(Piece->GetSettings().Kind==ETSAVEventPiece::ControlDesk)
		{
			ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Video switcher  /  Inputs"),ETSAVMenuAction::SelectSwitcher,true));
			ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Edit FOH desk and riser"),ETSAVMenuAction::EditFOH,true));
		}
		if(Piece->GetSettings().Kind==ETSAVEventPiece::Backdrop)
			ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Replace with pipe and drape"),ETSAVMenuAction::EditDrape,true));
	}
	if(Cast<ATSAVProjection>(SelectedActor))
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Edit screen and throw"),ETSAVMenuAction::ProjectionTool));
	if(Cast<ATSAVAudioActor>(SelectedActor))
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Edit audio equipment"),ETSAVMenuAction::AudioTool));
	if(auto* Model=Cast<ATSAVModel>(SelectedActor))
	{
		if(!Model->GetSpec().bStage)
			ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Room surface bounds"),ETSAVMenuAction::RoomSurfaces,true));
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Scale, edit and inventory"),ETSAVMenuAction::EditModel));
	}
	if(Cast<ATSAVStage>(SelectedActor))
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Decks, skirt and stairs"),ETSAVMenuAction::EditStage));
	if(Cast<ATSAVF34Rig>(SelectedActor))
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Edit F34 and motors"),ETSAVMenuAction::EditF34));
	if(Cast<ATSAVF34Rig>(SelectedActor))
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Check motor loads"),ETSAVMenuAction::RigPlan));
	if(Cast<ATSAVModel>(SelectedActor) || Cast<ATSAVStage>(SelectedActor))
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Check inventory"),ETSAVMenuAction::StockPlan));
	if(Cast<ATSAVAudioActor>(SelectedActor))
	{
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Aim and check PA coverage"),ETSAVMenuAction::CoveragePlan));
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Check PA loads"),ETSAVMenuAction::LoadPlan));
	}
	if(Cast<ATSAVLEDPanel>(SelectedActor))
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Panel power and circuits"),ETSAVMenuAction::PowerPlan));
	if(Cast<ATSAVSceneGenerator>(SelectedActor))
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Edit stage and scenery"),ETSAVMenuAction::OpenSceneBuilder));
	if (ContextSwitcher)
	{
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Open video switcher and monitors"),ETSAVMenuAction::SelectSwitcher,true));
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "SwitcherToolHeader", "VIDEO SWITCHER"), 13, AccentColor));
		UTextBlock* Status = CreateText(*WidgetTree, FText::Format(
			NSLOCTEXT("TSAVPreVis", "SwitcherStatus", "PROGRAM  {0}\nPREVIEW  {1}"),
			ContextSwitcher->GetBusInputLabel(TEXT("Program")), ContextSwitcher->GetBusInputLabel(TEXT("Preview"))), 11, PrimaryTextColor);
		if (UVerticalBoxSlot* StatusSlot = ContextToolPanel->AddChildToVerticalBox(Status))
		{
			StatusSlot->SetPadding(FMargin(0.0f, 6.0f));
		}

		UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>();
		ContextToolPanel->AddChildToVerticalBox(Actions);
		auto AddAction = [&](const FText& Label, const FName HandlerName)
		{
			UButton* Button = CreateModeButton(*WidgetTree, Label);
			FScriptDelegate Delegate;
			Delegate.BindUFunction(this, HandlerName);
			Button->OnClicked.Add(Delegate);
			AddCell(*Actions,Button);
		};
		AddAction(NSLOCTEXT("TSAVPreVis", "DiscoverVideoSources", "Refresh"), GET_FUNCTION_NAME_CHECKED(UTSAVMainWidget, SwitcherDiscoverClicked));
		AddAction(NSLOCTEXT("TSAVPreVis", "CutVideo", "CUT"), GET_FUNCTION_NAME_CHECKED(UTSAVMainWidget, SwitcherCutClicked));
		AddAction(NSLOCTEXT("TSAVPreVis", "AutoVideo", "AUTO"), GET_FUNCTION_NAME_CHECKED(UTSAVMainWidget, SwitcherAutoClicked));

		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "SwitcherInputs", "VISIBLE INPUTS (CAMERA / MEDIA / NDI)"), 10, MutedTextColor));
		for (const FTSAVVideoInput& Input : ContextSwitcher->Inputs)
		{
			if (Input.NotesOwnerId.IsValid()) continue;
			if (UVerticalBoxSlot* InputLabelSlot = ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, Input.Label, 10, PrimaryTextColor)))
			{
				InputLabelSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 1.0f));
			}
			UHorizontalBox* Crosspoints = WidgetTree->ConstructWidget<UHorizontalBox>();
			ContextToolPanel->AddChildToVerticalBox(Crosspoints);
			const FName BusNames[] = { TEXT("Preview"), TEXT("Program"), TEXT("Aux 1"), TEXT("Aux 2") };
			const TCHAR* BusLabels[] = { TEXT("PVW"), TEXT("PGM"), TEXT("AUX1"), TEXT("AUX2") };
			for (int32 Index = 0; Index < 4; ++Index)
			{
				UTSAVSwitcherInputButton* Button = WidgetTree->ConstructWidget<UTSAVSwitcherInputButton>();
				const bool bSelected = ContextSwitcher->GetBusInputId(BusNames[Index]) == Input.InputId;
				Button->SetContent(CreateText(*WidgetTree, FText::FromString(BusLabels[Index]), 9, PrimaryTextColor));
				TSAVPanel::Button(*Button,bSelected?TSAVDialog::Action:TSAVDialog::Surface,FMargin(4,6));
				Button->InitializeRoute(ContextSwitcher, Input.InputId, BusNames[Index]);
				Button->OnRouteClicked.AddUniqueDynamic(this, &UTSAVMainWidget::HandleSwitcherRouteClicked);
				AddCell(*Crosspoints,Button);
			}
		}

		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "AddStreamInputHeader", "MANUAL STREAM URL (OPTIONAL)"), 10, MutedTextColor));
		SwitcherInputNameField = CreateEditField(*WidgetTree, NSLOCTEXT("TSAVPreVis", "InputNameHint", "Input name"));
		SwitcherInputUrlField = CreateEditField(*WidgetTree, NSLOCTEXT("TSAVPreVis", "InputUrlHint", "Stream URL or bare NDI source name"));
		ContextToolPanel->AddChildToVerticalBox(SwitcherInputNameField);
		ContextToolPanel->AddChildToVerticalBox(SwitcherInputUrlField);
		UButton* AddUrl = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "AddInputButton", "Add Input"));
		AddUrl->OnClicked.AddDynamic(this, &UTSAVMainWidget::SwitcherAddUrlClicked);
		ContextToolPanel->AddChildToVerticalBox(AddUrl);
		return;
	}

	if (ContextLEDWall)
	{
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDConfiguratorHeader", "LED WALL CONFIGURATOR"), 13, AccentColor));
		UButton* OpenFullConfigurator = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "OpenFullLEDConfigurator", "Open LED wall configurator"));
		OpenFullConfigurator->SetBackgroundColor(TSAVDialog::Action);
		OpenFullConfigurator->OnClicked.AddDynamic(this, &UTSAVMainWidget::LEDWallOpenFullConfiguratorClicked);
		ContextToolPanel->AddChildToVerticalBox(OpenFullConfigurator);
		const FIntPoint WallResolution = ContextLEDWall->GetWallResolutionPixels();
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, FText::Format(
			NSLOCTEXT("TSAVPreVis", "LEDWallSummary", "{0} x {1} cabinets  |  {2} x {3} px\n{4} wide  |  {5} high"),
			FText::AsNumber(ContextLEDWall->Columns), FText::AsNumber(ContextLEDWall->Rows),
			FText::AsNumber(WallResolution.X), FText::AsNumber(WallResolution.Y),
			FText::FromString(TSAVUnits::Length(ContextLEDWall->GetWallWidthCm())), FText::FromString(TSAVUnits::Length(ContextLEDWall->GetWallHeightCm()))), 10, PrimaryTextColor));

		const auto& Wall=*ContextLEDWall;
		const int32 Active=Wall.PanelLinks.Num();
		const int32 Group=FMath::Max(Wall.PanelsPerCircuit,1);
		const double FullAmps=Wall.PanelWatts*FMath::Min(Active,Group)/FMath::Max(.01f,Wall.CircuitVolts*Wall.PanelPowerFactor);
		auto* PowerSummary=CreateText(*WidgetTree,FText::FromString(FString::Printf(
			TEXT("%s   |   %d active x %.0f W\n%.2f kW   /   %d circuits at %.0f V\n%.2f A largest group (PF %.2f)"),
			Wall.bPanelPowerConfirmed?TEXT("Wall rating"):TEXT("Estimate"),Active,Wall.PanelWatts,
			Active*Wall.PanelWatts/1000.,FMath::DivideAndRoundUp(Active,Group),Wall.CircuitVolts,FullAmps,Wall.PanelPowerFactor)),10,PrimaryTextColor);
		PowerSummary->SetAutoWrapText(true);
		ContextToolPanel->AddChildToVerticalBox(PowerSummary)->SetPadding(FMargin(0,5));
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Check circuits and overrides"),ETSAVMenuAction::PowerPlan));

		LEDWallFields.SetNum(LEDFieldCount);
		auto AddLEDField = [&](const int32 Index, const FText& Label, const FString& Value, const FText& Hint = FText::GetEmpty())
		{
			const auto Kind = Index==LEDCurvedColumns || Index==LEDFlatRows ? ETSAVNumber::Indices :
				Index>=LEDColumnSeams && Index<=LEDFlatRows ? ETSAVNumber::List :
				Index==LEDColumns || Index==LEDRows || Index==LEDPanelResolutionX || Index==LEDPanelResolutionY ||
				(Index>=LEDCanvasWidth && Index<=LEDCanvasY) ? ETSAVNumber::Whole : ETSAVNumber::Real;
			UEditableTextBox* Field = CreateEditField(*WidgetTree, Hint, Kind);
			Field->SetText(FText::FromString(Value));
			LEDWallFields[Index] = Field;
			AddLabeledField(*WidgetTree, *ContextToolPanel, Label, *Field);
		};
		AddLEDField(LEDColumns, NSLOCTEXT("TSAVPreVis", "LEDColumns", "COLUMNS"), FString::FromInt(ContextLEDWall->Columns));
		AddLEDField(LEDRows, NSLOCTEXT("TSAVPreVis", "LEDRows", "ROWS"), FString::FromInt(ContextLEDWall->Rows));
		AddLEDField(LEDPanelWidth, FText::FromString(FString::Printf(TEXT("CABINET WIDTH (%s)"),TSAVUnits::DetailUnit())), TSAVUnits::Number(TSAVUnits::Short(ContextLEDWall->PanelWidthCm),8));
		AddLEDField(LEDPanelHeight, FText::FromString(FString::Printf(TEXT("CABINET HEIGHT (%s)"),TSAVUnits::DetailUnit())), TSAVUnits::Number(TSAVUnits::Short(ContextLEDWall->PanelHeightCm),8));
		AddLEDField(LEDPanelDepth, FText::FromString(FString::Printf(TEXT("CABINET DEPTH (%s)"),TSAVUnits::DetailUnit())), TSAVUnits::Number(TSAVUnits::Short(ContextLEDWall->WallDepthCm),8));
		AddLEDField(LEDPanelResolutionX, NSLOCTEXT("TSAVPreVis", "LEDPanelResX", "CABINET RESOLUTION X"), FString::FromInt(ContextLEDWall->PanelResolutionX));
		AddLEDField(LEDPanelResolutionY, NSLOCTEXT("TSAVPreVis", "LEDPanelResY", "CABINET RESOLUTION Y"), FString::FromInt(ContextLEDWall->PanelResolutionY));
		AddLEDField(LEDPanelGap, FText::FromString(FString::Printf(TEXT("CABINET GAP (%s)"),TSAVUnits::DetailUnit())), TSAVUnits::Number(TSAVUnits::Short(ContextLEDWall->PanelGapCm),8));
		AddLEDField(LEDBorder, FText::FromString(FString::Printf(TEXT("BORDER / CHAMFER (%s)"),TSAVUnits::DetailUnit())), TSAVUnits::Number(TSAVUnits::Short(ContextLEDWall->BorderCm),8));
		AddLEDField(LEDRoundRadius, FText::FromString(FString::Printf(TEXT("ROUND EDGE RADIUS (%s)"),TSAVUnits::DistanceUnit())), TSAVUnits::Number(TSAVUnits::ToDisplay(ContextLEDWall->RoundEdgeRadiusMeters*100.),8));
		AddLEDField(LEDCanvasWidth, NSLOCTEXT("TSAVPreVis", "LEDCanvasWidth", "PROCESSOR CANVAS WIDTH"), FString::FromInt(ContextLEDWall->CanvasResolution.X));
		AddLEDField(LEDCanvasHeight, NSLOCTEXT("TSAVPreVis", "LEDCanvasHeight", "PROCESSOR CANVAS HEIGHT"), FString::FromInt(ContextLEDWall->CanvasResolution.Y));
		AddLEDField(LEDCanvasX, NSLOCTEXT("TSAVPreVis", "LEDCanvasX", "CANVAS X"), FString::FromInt(ContextLEDWall->CanvasPosition.X));
		AddLEDField(LEDCanvasY, NSLOCTEXT("TSAVPreVis", "LEDCanvasY", "CANVAS Y"), FString::FromInt(ContextLEDWall->CanvasPosition.Y));
		AddLEDField(LEDColumnSeams, NSLOCTEXT("TSAVPreVis", "LEDColumnSeams", "COLUMN SEAM ANGLES (CSV)"), JoinFloatValues(ContextLEDWall->ColumnSeamAnglesDegrees), NSLOCTEXT("TSAVPreVis", "LEDColumnSeamHint", "Example: 0, 15, 15, 0"));
		AddLEDField(LEDRowSeams, NSLOCTEXT("TSAVPreVis", "LEDRowSeams", "ROW SEAM ANGLES (CSV)"), JoinFloatValues(ContextLEDWall->RowSeamAnglesDegrees));
		AddLEDField(LEDCurvedColumns, NSLOCTEXT("TSAVPreVis", "LEDCurvedColumns", "INTERNALLY CURVED COLUMNS (1-BASED CSV)"), JoinEnabledIndices(ContextLEDWall->ColumnInternalCurveEnabled), NSLOCTEXT("TSAVPreVis", "LEDCurvedColumnsHint", "Example: 3, 4"));
		AddLEDField(LEDCurveAnglesA, NSLOCTEXT("TSAVPreVis", "LEDCurveA", "INTERNAL CURVE A ANGLES (CSV)"), JoinFloatValues(ContextLEDWall->ColumnInternalCurveAngleADegrees));
		AddLEDField(LEDCurveAnglesB, NSLOCTEXT("TSAVPreVis", "LEDCurveB", "INTERNAL CURVE B ANGLES (CSV)"), JoinFloatValues(ContextLEDWall->ColumnInternalCurveAngleBDegrees));
		AddLEDField(LEDFlatRows, NSLOCTEXT("TSAVPreVis", "LEDFlatRows", "ROWS IGNORING COLUMN CURVES (1-BASED CSV)"), JoinEnabledIndices(ContextLEDWall->RowIgnoreInternalColumnCurves));
		AddLEDField(LEDEmissiveStrength, NSLOCTEXT("TSAVPreVis", "LEDEmissive", "VIDEO BRIGHTNESS"), FString::SanitizeFloat(ContextLEDWall->EmissiveStrength));

		LEDLinkPatternCombo = WidgetTree->ConstructWidget<UComboBoxString>();
		LEDLinkPatternCombo->AddOption(TEXT("Rows: Left to Right"));
		LEDLinkPatternCombo->AddOption(TEXT("Rows: Serpentine"));
		LEDLinkPatternCombo->SetSelectedIndex(static_cast<int32>(ContextLEDWall->LinkPattern));
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDLinkPattern", "SIGNAL LINK PATTERN"), 10, MutedTextColor));
		ContextToolPanel->AddChildToVerticalBox(LEDLinkPatternCombo);

		LEDSubpixelCombo = WidgetTree->ConstructWidget<UComboBoxString>();
		LEDSubpixelCombo->AddOption(TEXT("Off (Solid Video)"));
		LEDSubpixelCombo->AddOption(TEXT("Rectangle RGB"));
		LEDSubpixelCombo->AddOption(TEXT("Round RGB"));
		LEDSubpixelCombo->AddOption(TEXT("Round Linear"));
		LEDSubpixelCombo->SetSelectedIndex(static_cast<int32>(ContextLEDWall->SubpixelLayout));
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDSubpixelLayout", "SUBPIXEL LAYOUT"), 10, MutedTextColor));
		ContextToolPanel->AddChildToVerticalBox(LEDSubpixelCombo);

		UButton* ApplyConfiguration = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "ApplyLEDConfiguration", "Apply and rebuild LED wall"));
		ApplyConfiguration->SetBackgroundColor(TSAVDialog::Action);
		ApplyConfiguration->OnClicked.AddDynamic(this, &UTSAVMainWidget::LEDWallApplyConfigurationClicked);
		ContextToolPanel->AddChildToVerticalBox(ApplyConfiguration);
		UButton* ToggleSeams = CreateModeButton(*WidgetTree, ContextLEDWall->bShowPanelSeams
			? NSLOCTEXT("TSAVPreVis", "HideLEDSeams", "Hide Cabinet Seams") : NSLOCTEXT("TSAVPreVis", "ShowLEDSeams", "Show Cabinet Seams"));
		ToggleSeams->OnClicked.AddDynamic(this, &UTSAVMainWidget::LEDWallToggleSeamsClicked);
		ContextToolPanel->AddChildToVerticalBox(ToggleSeams);

		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDPanelShapeHeader", "INDIVIDUAL CABINET SHAPE"), 12, AccentColor));
		LEDPanelColumnField = CreateEditField(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDPanelColumnHint", "1-based column"), ETSAVNumber::Whole);
		LEDPanelRowField = CreateEditField(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDPanelRowHint", "1-based row"), ETSAVNumber::Whole);
		AddLabeledField(*WidgetTree, *ContextToolPanel, NSLOCTEXT("TSAVPreVis", "LEDPanelColumn", "COLUMN"), *LEDPanelColumnField);
		AddLabeledField(*WidgetTree, *ContextToolPanel, NSLOCTEXT("TSAVPreVis", "LEDPanelRow", "ROW"), *LEDPanelRowField);
		LEDPanelStyleCombo = WidgetTree->ConstructWidget<UComboBoxString>();
		if (const UEnum* EdgeEnum = StaticEnum<ETSAVLEDPanelEdgeStyle>())
		{
			for (int32 Index = 0; Index < EdgeEnum->NumEnums() - 1; ++Index) { LEDPanelStyleCombo->AddOption(EdgeEnum->GetDisplayNameTextByIndex(Index).ToString()); }
		}
		LEDPanelStyleCombo->SetSelectedIndex(0);
		ContextToolPanel->AddChildToVerticalBox(LEDPanelStyleCombo);
		UButton* ApplyPanelStyle = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "ApplyLEDPanelStyle", "Apply Cabinet Shape"));
		ApplyPanelStyle->OnClicked.AddDynamic(this, &UTSAVMainWidget::LEDWallApplyPanelStyleClicked);
		ContextToolPanel->AddChildToVerticalBox(ApplyPanelStyle);
	}

	if (ContextMediaSurface)
	{
		ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Video switcher  /  Inputs"),ETSAVMenuAction::SelectSwitcher,true));
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "VideoRouteHeader", "VIDEO ROUTING"), 13, AccentColor));
		ATSAVVideoSwitcher* Switcher = ContextMediaSurface->GetVideoSwitcher();
		if (!Switcher && GetWorld())
		{
			for (TActorIterator<ATSAVVideoSwitcher> It(GetWorld()); It; ++It)
			{
				Switcher = *It;
				break;
			}
		}
		ContextSwitcher = Switcher;
		const bool bConfidence = ContextMediaSurface->IsA<ATSAVConfidenceMonitor>();
		const bool bDirectInput = bConfidence && ContextMediaSurface->bUseVideoSwitcher &&
			ATSAVVideoSwitcher::IsConfidenceBus(ContextMediaSurface->VideoBusName);
		const FText RouteText = bDirectInput
			? FText::Format(NSLOCTEXT("TSAVPreVis", "ConfidenceDirectInput", "Direct input / {0}"),
				Switcher ? Switcher->GetBusInputLabel(ContextMediaSurface->VideoBusName) : NSLOCTEXT("TSAVPreVis", "MonitorUnlinked", "Disconnected"))
			: ContextMediaSurface->bUseVideoSwitcher
			? FText::Format(NSLOCTEXT("TSAVPreVis", "CurrentVideoRoute", "Following {0}"), FText::FromName(ContextMediaSurface->VideoBusName))
			: NSLOCTEXT("TSAVPreVis", "DirectVideoRoute", "Direct Media Source");
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, RouteText, 11, PrimaryTextColor));
		if (!ContextSwitcher)
		{
			ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "NoSwitcher", "Add a Video Switcher to enable live bus routing."), 10, MutedTextColor));
			return;
		}
		const TCHAR* Labels[] = { TEXT("Program"), TEXT("Preview"), TEXT("Aux 1"), TEXT("Aux 2") };
		const FName Handlers[] = {
			GET_FUNCTION_NAME_CHECKED(UTSAVMainWidget, SurfaceRouteProgramClicked), GET_FUNCTION_NAME_CHECKED(UTSAVMainWidget, SurfaceRoutePreviewClicked),
			GET_FUNCTION_NAME_CHECKED(UTSAVMainWidget, SurfaceRouteAux1Clicked), GET_FUNCTION_NAME_CHECKED(UTSAVMainWidget, SurfaceRouteAux2Clicked) };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			UButton* Button = CreateModeButton(*WidgetTree, FText::FromString(Labels[Index]));
			FScriptDelegate Delegate;
			Delegate.BindUFunction(this, Handlers[Index]);
			Button->OnClicked.Add(Delegate);
			if (UVerticalBoxSlot* RouteSlot = ContextToolPanel->AddChildToVerticalBox(Button))
			{
				RouteSlot->SetPadding(FMargin(0.0f, 1.0f));
			}
		}
		if (bConfidence)
		{
			ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree,
				NSLOCTEXT("TSAVPreVis", "ConfidenceTools", "In Video switcher, choose Load notes for a PNG or JPEG, or Direct input to keep this monitor on one feed."), 10, MutedTextColor));
			return;
		}
		UButton* DirectButton = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "DirectMediaButton", "Use Direct Media Source"));
		DirectButton->OnClicked.AddDynamic(this, &UTSAVMainWidget::SurfaceRouteDirectClicked);
		ContextToolPanel->AddChildToVerticalBox(DirectButton);
		return;
	}

	if (ContextCamera)
	{
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "CameraToolHeader", "CAMERA CONFIGURATION"), 13, AccentColor));
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, ContextCamera->CameraLabel, 11, PrimaryTextColor));

		CameraTypeCombo = WidgetTree->ConstructWidget<UComboBoxString>();
		if (const UEnum* Enum = StaticEnum<ETSAVCameraType>())
		{
			for (int32 Index = 0; Index < Enum->NumEnums() - 1; ++Index) { CameraTypeCombo->AddOption(Enum->GetDisplayNameTextByIndex(Index).ToString()); }
		}
		CameraTypeCombo->SetSelectedIndex(static_cast<int32>(ContextCamera->CameraType));
		CameraTypeCombo->OnSelectionChanged.AddDynamic(this, &UTSAVMainWidget::CameraTypeChanged);
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "CameraTypeLabel", "CAMERA TYPE"), 10, MutedTextColor));
		ContextToolPanel->AddChildToVerticalBox(CameraTypeCombo);

		CameraLensCombo = WidgetTree->ConstructWidget<UComboBoxString>();
		if (const UEnum* Enum = StaticEnum<ETSAVLensPreset>())
		{
			for (int32 Index = 0; Index < Enum->NumEnums() - 1; ++Index) { CameraLensCombo->AddOption(Enum->GetDisplayNameTextByIndex(Index).ToString()); }
		}
		CameraLensCombo->SetSelectedIndex(static_cast<int32>(ContextCamera->LensPreset));
		CameraLensCombo->OnSelectionChanged.AddDynamic(this, &UTSAVMainWidget::CameraLensChanged);
		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LensPresetLabel", "LENS PRESET"), 10, MutedTextColor));
		ContextToolPanel->AddChildToVerticalBox(CameraLensCombo);

		CameraFocalLengthField = CreateEditField(*WidgetTree, FText::GetEmpty(), ETSAVNumber::Real);
		CameraFocalLengthField->SetText(FText::FromString(TSAVUnits::Number(ContextCamera->FocalLengthMm/(TSAVUnits::Feet()?25.4:1.),7)));
		CameraFocalLengthField->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::CameraFocalLengthCommitted);
		AddLabeledField(*WidgetTree, *ContextToolPanel, FText::FromString(TSAVUnits::Feet()?TEXT("FOCAL LENGTH (in)"):TEXT("FOCAL LENGTH (mm)")), *CameraFocalLengthField);
		CameraApertureField = CreateEditField(*WidgetTree, FText::GetEmpty(), ETSAVNumber::Real);
		CameraApertureField->SetText(FText::FromString(TSAVUnits::Number(ContextCamera->Aperture,5)));
		CameraApertureField->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::CameraApertureCommitted);
		AddLabeledField(*WidgetTree, *ContextToolPanel, NSLOCTEXT("TSAVPreVis", "ApertureLabel", "APERTURE (F-STOP)"), *CameraApertureField);
		CameraFocusField = CreateEditField(*WidgetTree, FText::GetEmpty(), ETSAVNumber::Real);
		CameraFocusField->SetText(FText::FromString(TSAVUnits::Number(TSAVUnits::ToDisplay(ContextCamera->FocusDistanceCm))));
		CameraFocusField->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::CameraFocusCommitted);
		AddLabeledField(*WidgetTree, *ContextToolPanel, FText::FromString(FString::Printf(TEXT("FOCUS DISTANCE (%s)"),TSAVUnits::DistanceUnit())), *CameraFocusField);

		ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "PtzHeader", "PTZ / VISCA OVER IP"), 12, AccentColor));
		CameraViscaIpField = CreateEditField(*WidgetTree, FText::GetEmpty());
		CameraViscaIpField->SetText(FText::FromString(ContextCamera->ViscaIpAddress));
		CameraViscaIpField->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::CameraViscaIpCommitted);
		AddLabeledField(*WidgetTree, *ContextToolPanel, NSLOCTEXT("TSAVPreVis", "ViscaIpLabel", "CAMERA IP"), *CameraViscaIpField);
		CameraViscaPortField = CreateEditField(*WidgetTree, FText::GetEmpty(), ETSAVNumber::Whole);
		// Keep editable numbers parseable by Atoi/Atof, including five-digit VISCA ports.
		CameraViscaPortField->SetText(FText::FromString(FString::FromInt(ContextCamera->ViscaPort)));
		CameraViscaPortField->OnTextCommitted.AddDynamic(this, &UTSAVMainWidget::CameraViscaPortCommitted);
		AddLabeledField(*WidgetTree, *ContextToolPanel, NSLOCTEXT("TSAVPreVis", "ViscaPortLabel", "VISCA UDP PORT"), *CameraViscaPortField);
		CameraPanField = CreateEditField(*WidgetTree, FText::GetEmpty(), ETSAVNumber::Real); CameraPanField->SetText(FText::FromString(TSAVUnits::Number(ContextCamera->PanDegrees,4)));
		CameraTiltField = CreateEditField(*WidgetTree, FText::GetEmpty(), ETSAVNumber::Real); CameraTiltField->SetText(FText::FromString(TSAVUnits::Number(ContextCamera->TiltDegrees,4)));
		CameraZoomField = CreateEditField(*WidgetTree, FText::GetEmpty(), ETSAVNumber::Real); CameraZoomField->SetText(FText::FromString(TSAVUnits::Number(ContextCamera->ZoomNormalized,7)));
		AddLabeledField(*WidgetTree, *ContextToolPanel, NSLOCTEXT("TSAVPreVis", "PanLabel", "PAN (-170 TO 170)"), *CameraPanField);
		AddLabeledField(*WidgetTree, *ContextToolPanel, NSLOCTEXT("TSAVPreVis", "TiltLabel", "TILT (-30 TO 90)"), *CameraTiltField);
		AddLabeledField(*WidgetTree, *ContextToolPanel, NSLOCTEXT("TSAVPreVis", "ZoomLabel", "ZOOM (0 TO 1)"), *CameraZoomField);

		UButton* EnableVisca = CreateModeButton(*WidgetTree, ContextCamera->bEnableViscaOverIp
			? NSLOCTEXT("TSAVPreVis", "DisableVisca", "Disable VISCA Output") : NSLOCTEXT("TSAVPreVis", "EnableVisca", "Enable VISCA Output"));
		EnableVisca->OnClicked.AddDynamic(this, &UTSAVMainWidget::CameraToggleViscaClicked);
		ContextToolPanel->AddChildToVerticalBox(EnableVisca);
		UButton* ApplyPtz = CreateModeButton(*WidgetTree, ContextCamera->bEnableViscaOverIp
			? NSLOCTEXT("TSAVPreVis", "ApplyPtz", "Apply / Send PTZ") : NSLOCTEXT("TSAVPreVis", "PreviewPtz", "Apply PTZ to preview"));
		ApplyPtz->OnClicked.AddDynamic(this, &UTSAVMainWidget::CameraApplyPtzClicked);
		ContextToolPanel->AddChildToVerticalBox(ApplyPtz);
		UHorizontalBox* PtzActions = WidgetTree->ConstructWidget<UHorizontalBox>();
		ContextToolPanel->AddChildToVerticalBox(PtzActions);
		UButton* Home = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "ViscaHome", "HOME"));
		Home->OnClicked.AddDynamic(this, &UTSAVMainWidget::CameraViscaHomeClicked);
		AddCell(*PtzActions,Home);
		UButton* Stop = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "ViscaStop", "STOP"));
		Stop->OnClicked.AddDynamic(this, &UTSAVMainWidget::CameraViscaStopClicked);
		Stop->SetBackgroundColor(TSAVDialog::Danger);
		AddCell(*PtzActions,Stop);
		UButton* ViewThrough = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "ViewThroughCamera", "View Through Camera"));
		ViewThrough->OnClicked.AddDynamic(this, &UTSAVMainWidget::CameraViewThroughClicked);
		ContextToolPanel->AddChildToVerticalBox(ViewThrough);
		UButton* ReturnEditor = CreateModeButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "ReturnEditorCamera", "Return to Editor Camera"));
		ReturnEditor->OnClicked.AddDynamic(this, &UTSAVMainWidget::CameraReturnToEditorClicked);
		ContextToolPanel->AddChildToVerticalBox(ReturnEditor);
	}
}

void UTSAVMainWidget::HandleSwitcherRouteClicked(ATSAVVideoSwitcher* Switcher, const FGuid InputId, const FName BusName)
{
	if (!Switcher) { return; }
	const FString Before = Switcher->CaptureTSAVState();
	Switcher->SetBusInput(BusName, InputId);
	CommitContextState(Switcher, Before, FText::Format(NSLOCTEXT("TSAVPreVis", "RouteBusCommand", "Route {0}"), FText::FromName(BusName)));
	BuildContextTools(Switcher);
}

void UTSAVMainWidget::SwitcherDiscoverClicked()
{
	if (!ContextSwitcher) { return; }
	const FString Before = ContextSwitcher->CaptureTSAVState();
	ContextSwitcher->DiscoverSources();
	CommitContextState(ContextSwitcher, Before, NSLOCTEXT("TSAVPreVis", "DiscoverSourcesCommand", "Discover Video Sources"));
	BuildContextTools(ContextSwitcher);
}

void UTSAVMainWidget::SwitcherCutClicked()
{
	if (!ContextSwitcher) { return; }
	const FString Before = ContextSwitcher->CaptureTSAVState();
	ContextSwitcher->Cut();
	CommitContextState(ContextSwitcher, Before, NSLOCTEXT("TSAVPreVis", "SwitcherCutCommand", "Switcher Cut"));
	BuildContextTools(ContextSwitcher);
}

void UTSAVMainWidget::SwitcherAutoClicked()
{
	if (!ContextSwitcher) { return; }
	const FString Before = ContextSwitcher->CaptureTSAVState();
	ContextSwitcher->AutoTransition();
	CommitContextState(ContextSwitcher, Before, NSLOCTEXT("TSAVPreVis", "SwitcherAutoCommand", "Switcher Auto"));
	BuildContextTools(ContextSwitcher);
}

void UTSAVMainWidget::SwitcherAddUrlClicked()
{
	if (!ContextSwitcher || !SwitcherInputUrlField) { return; }
	const FString Before = ContextSwitcher->CaptureTSAVState();
	ContextSwitcher->AddStreamInput(SwitcherInputNameField ? SwitcherInputNameField->GetText() : FText::GetEmpty(), SwitcherInputUrlField->GetText().ToString());
	CommitContextState(ContextSwitcher, Before, NSLOCTEXT("TSAVPreVis", "AddVideoInputCommand", "Add Video Input"));
	BuildContextTools(ContextSwitcher);
}

void UTSAVMainWidget::LEDWallApplyConfigurationClicked()
{
	using namespace TSAVMainWidget::Private;
	if (!ContextLEDWall || LEDWallFields.Num() != LEDFieldCount) { return; }
	const FString Before = ContextLEDWall->CaptureTSAVState();
	auto TextAt = [&](const int32 Index) { return LEDWallFields.IsValidIndex(Index) && LEDWallFields[Index] ? LEDWallFields[Index]->GetText().ToString() : FString(); };
	auto IntAt = [&](const int32 Index, const int32 Fallback) { const FString Text = TextAt(Index); return Text.IsEmpty() ? Fallback : FCString::Atoi(*Text); };
	auto FloatAt = [&](const int32 Index, const float Fallback)
    {
        const FString S=TextAt(Index); if(!S.IsNumeric())return Fallback;
        const double V=FCString::Atod(*S);
        if(Index==LEDRoundRadius)return float(TSAVUnits::ToCm(V)*.01);
        if(Index==LEDPanelWidth||Index==LEDPanelHeight||Index==LEDPanelDepth||Index==LEDPanelGap||Index==LEDBorder)return float(TSAVUnits::ShortCm(V));
        return float(V);
    };

	const FVector2D OldSize(ContextLEDWall->GetEffectivePanelWidthCm(),ContextLEDWall->GetEffectivePanelHeightCm());
	const FIntPoint OldPixels=ContextLEDWall->GetEffectivePanelResolution();
	const int32 OldColumns = FMath::Clamp(ContextLEDWall->Columns, 1, 64);
	const int32 OldRows = FMath::Clamp(ContextLEDWall->Rows, 1, 64);
	const TArray<ETSAVLEDPanelEdgeStyle> OldStyles = ContextLEDWall->PanelEdgeStyles;
	ContextLEDWall->Columns = FMath::Clamp(IntAt(LEDColumns, ContextLEDWall->Columns), 1, 64);
	ContextLEDWall->Rows = FMath::Clamp(IntAt(LEDRows, ContextLEDWall->Rows), 1, 64);
	ContextLEDWall->bUsePanelDefinition = false;
	ContextLEDWall->PanelWidthCm = FMath::Max(FloatAt(LEDPanelWidth, ContextLEDWall->PanelWidthCm), 10.0f);
	ContextLEDWall->PanelHeightCm = FMath::Max(FloatAt(LEDPanelHeight, ContextLEDWall->PanelHeightCm), 10.0f);
	ContextLEDWall->WallDepthCm = FMath::Max(FloatAt(LEDPanelDepth, ContextLEDWall->WallDepthCm), 1.0f);
	ContextLEDWall->PanelResolutionX = FMath::Max(IntAt(LEDPanelResolutionX, ContextLEDWall->PanelResolutionX), 1);
	ContextLEDWall->PanelResolutionY = FMath::Max(IntAt(LEDPanelResolutionY, ContextLEDWall->PanelResolutionY), 1);
	if(OldPixels!=ContextLEDWall->GetEffectivePanelResolution() ||
		!OldSize.Equals(FVector2D(ContextLEDWall->GetEffectivePanelWidthCm(),ContextLEDWall->GetEffectivePanelHeightCm()),.001))
		ContextLEDWall->bPanelPowerConfirmed=false;
	ContextLEDWall->PanelGapCm = FMath::Max(FloatAt(LEDPanelGap, ContextLEDWall->PanelGapCm), 0.0f);
	ContextLEDWall->BorderCm = FMath::Max(FloatAt(LEDBorder, ContextLEDWall->BorderCm), 0.0f);
	ContextLEDWall->RoundEdgeRadiusMeters = FMath::Max(static_cast<double>(FloatAt(LEDRoundRadius, static_cast<float>(ContextLEDWall->RoundEdgeRadiusMeters))), 0.5);
	ContextLEDWall->ColumnSeamAnglesDegrees = ParseAngles(TextAt(LEDColumnSeams), FMath::Max(ContextLEDWall->Columns - 1, 0));
	ContextLEDWall->RowSeamAnglesDegrees = ParseAngles(TextAt(LEDRowSeams), FMath::Max(ContextLEDWall->Rows - 1, 0));
	ContextLEDWall->ColumnInternalCurveEnabled = ParseEnabledIndices(TextAt(LEDCurvedColumns), ContextLEDWall->Columns);
	ContextLEDWall->ColumnInternalCurveAngleADegrees = ParseAngles(TextAt(LEDCurveAnglesA), ContextLEDWall->Columns);
	ContextLEDWall->ColumnInternalCurveAngleBDegrees = ParseAngles(TextAt(LEDCurveAnglesB), ContextLEDWall->Columns);
	ContextLEDWall->RowIgnoreInternalColumnCurves = ParseEnabledIndices(TextAt(LEDFlatRows), ContextLEDWall->Rows);
	ContextLEDWall->EmissiveStrength = FMath::Max(FloatAt(LEDEmissiveStrength, ContextLEDWall->EmissiveStrength), 0.0f);
	ContextLEDWall->LinkPattern = LEDLinkPatternCombo && LEDLinkPatternCombo->GetSelectedIndex() == 0
		? ETSAVLEDLinkPattern::RowsLeftToRight : ETSAVLEDLinkPattern::RowsSerpentine;
	ContextLEDWall->SubpixelLayout = static_cast<ETSAVLEDSubpixelLayout>(FMath::Clamp(LEDSubpixelCombo ? LEDSubpixelCombo->GetSelectedIndex() : 0, 0, 3));

	ContextLEDWall->PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square, ContextLEDWall->Columns * ContextLEDWall->Rows);
	for (int32 Row = 0; Row < FMath::Min(OldRows, ContextLEDWall->Rows); ++Row)
	{
		for (int32 Column = 0; Column < FMath::Min(OldColumns, ContextLEDWall->Columns); ++Column)
		{
			const int32 OldIndex = Row * OldColumns + Column;
			const int32 NewIndex = Row * ContextLEDWall->Columns + Column;
			if (OldStyles.IsValidIndex(OldIndex)) { ContextLEDWall->PanelEdgeStyles[NewIndex] = OldStyles[OldIndex]; }
		}
	}

	ContextLEDWall->CanvasPosition.X = FMath::Max(IntAt(LEDCanvasX, ContextLEDWall->CanvasPosition.X), 0);
	ContextLEDWall->CanvasPosition.Y = FMath::Max(IntAt(LEDCanvasY, ContextLEDWall->CanvasPosition.Y), 0);
	const int32 MinimumCanvasWidth = ContextLEDWall->CanvasPosition.X + ContextLEDWall->Columns * ContextLEDWall->PanelResolutionX;
	const int32 MinimumCanvasHeight = ContextLEDWall->CanvasPosition.Y + ContextLEDWall->Rows * ContextLEDWall->PanelResolutionY;
	ContextLEDWall->CanvasResolution.X = FMath::Max(IntAt(LEDCanvasWidth, ContextLEDWall->CanvasResolution.X), MinimumCanvasWidth);
	ContextLEDWall->CanvasResolution.Y = FMath::Max(IntAt(LEDCanvasHeight, ContextLEDWall->CanvasResolution.Y), MinimumCanvasHeight);
	ContextLEDWall->bUseCanvasMapping = true;
	ContextLEDWall->RebuildPanelLayout();
	ContextLEDWall->RefreshMedia();
	CommitContextState(ContextLEDWall, Before, NSLOCTEXT("TSAVPreVis", "ConfigureLEDWallCommand", "Configure LED Wall"));
	BuildContextTools(ContextLEDWall);
}

void UTSAVMainWidget::LEDWallToggleSeamsClicked()
{
	if (!ContextLEDWall) { return; }
	const FString Before = ContextLEDWall->CaptureTSAVState();
	ContextLEDWall->bShowPanelSeams = !ContextLEDWall->bShowPanelSeams;
	ContextLEDWall->RebuildPanelLayout();
	CommitContextState(ContextLEDWall, Before, NSLOCTEXT("TSAVPreVis", "ToggleLEDSeamsCommand", "Toggle LED Cabinet Seams"));
	BuildContextTools(ContextLEDWall);
}

void UTSAVMainWidget::LEDWallApplyPanelStyleClicked()
{
	if (!ContextLEDWall || !LEDPanelColumnField || !LEDPanelRowField || !LEDPanelStyleCombo) { return; }
	const int32 Column = FCString::Atoi(*LEDPanelColumnField->GetText().ToString()) - 1;
	const int32 Row = FCString::Atoi(*LEDPanelRowField->GetText().ToString()) - 1;
	const int32 StyleIndex = LEDPanelStyleCombo->GetSelectedIndex();
	const int32 PanelIndex = Row * ContextLEDWall->Columns + Column;
	if (Column < 0 || Column >= ContextLEDWall->Columns || Row < 0 || Row >= ContextLEDWall->Rows ||
		!ContextLEDWall->PanelEdgeStyles.IsValidIndex(PanelIndex) || StyleIndex < 0) { return; }
	const FString Before = ContextLEDWall->CaptureTSAVState();
	ContextLEDWall->PanelEdgeStyles[PanelIndex] = static_cast<ETSAVLEDPanelEdgeStyle>(FMath::Clamp(StyleIndex, 0, static_cast<int32>(ETSAVLEDPanelEdgeStyle::Disabled)));
	ContextLEDWall->RebuildPanelLayout();
	CommitContextState(ContextLEDWall, Before, NSLOCTEXT("TSAVPreVis", "ShapeLEDCabinetCommand", "Shape LED Cabinet"));
	BuildContextTools(ContextLEDWall);
}

void UTSAVMainWidget::LEDWallOpenFullConfiguratorClicked()
{
	if (!ContextLEDWall || !GetOwningPlayer())
	{
		return;
	}
	if (!LEDWallConfiguratorScreen)
	{
		LEDWallConfiguratorScreen = CreateWidget<UTSAVLEDWallConfiguratorWidget>(GetOwningPlayer());
	}
	LEDWallConfiguratorScreen->OpenForWall(ContextLEDWall);
	if (!LEDWallConfiguratorScreen->IsInViewport())
	{
		OpenTool(LEDWallConfiguratorScreen);
		LEDWallConfiguratorScreen->OpenForWall(ContextLEDWall);
	}
}

void UTSAVMainWidget::RouteContextSurface(const FName BusName)
{
	if (!ContextMediaSurface || !ContextSwitcher) { return; }
	const FString Before = ContextMediaSurface->CaptureTSAVState();
	ContextMediaSurface->SetVideoRoute(ContextSwitcher, BusName);
	CommitContextState(ContextMediaSurface, Before, NSLOCTEXT("TSAVPreVis", "SetVideoRouteCommand", "Set Video Route"));
	BuildContextTools(ContextMediaSurface);
}

void UTSAVMainWidget::SurfaceRouteProgramClicked() { RouteContextSurface(TEXT("Program")); }
void UTSAVMainWidget::SurfaceRoutePreviewClicked() { RouteContextSurface(TEXT("Preview")); }
void UTSAVMainWidget::SurfaceRouteAux1Clicked() { RouteContextSurface(TEXT("Aux 1")); }
void UTSAVMainWidget::SurfaceRouteAux2Clicked() { RouteContextSurface(TEXT("Aux 2")); }

void UTSAVMainWidget::SurfaceRouteDirectClicked()
{
	if (!ContextMediaSurface) { return; }
	const FString Before = ContextMediaSurface->CaptureTSAVState();
	ContextMediaSurface->ClearVideoRoute();
	CommitContextState(ContextMediaSurface, Before, NSLOCTEXT("TSAVPreVis", "DirectVideoCommand", "Use Direct Video Source"));
	BuildContextTools(ContextMediaSurface);
}

void UTSAVMainWidget::CameraTypeChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	if (!ContextCamera || !CameraTypeCombo || SelectionType == ESelectInfo::Direct) { return; }
	const FString Before = ContextCamera->CaptureTSAVState();
	ContextCamera->SetCameraType(static_cast<ETSAVCameraType>(CameraTypeCombo->FindOptionIndex(SelectedItem)));
	CommitContextState(ContextCamera, Before, NSLOCTEXT("TSAVPreVis", "CameraTypeCommand", "Change Camera Type"));
	BuildContextTools(ContextCamera);
}

void UTSAVMainWidget::CameraLensChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	if (!ContextCamera || !CameraLensCombo || SelectionType == ESelectInfo::Direct) { return; }
	const FString Before = ContextCamera->CaptureTSAVState();
	ContextCamera->SetLensPreset(static_cast<ETSAVLensPreset>(CameraLensCombo->FindOptionIndex(SelectedItem)));
	CommitContextState(ContextCamera, Before, NSLOCTEXT("TSAVPreVis", "CameraLensCommand", "Change Camera Lens"));
	BuildContextTools(ContextCamera);
}

void UTSAVMainWidget::CameraFocalLengthCommitted(const FText& Text, ETextCommit::Type)
{
	if (!ContextCamera) { return; }
	const FString Before = ContextCamera->CaptureTSAVState();
	ContextCamera->SetLens(FCString::Atod(*Text.ToString())*(TSAVUnits::Feet()?25.4:1.), ContextCamera->Aperture, ContextCamera->FocusDistanceCm);
	if (ContextCamera->IsPTZ())
	{
		// The next Apply PTZ must keep this focal length when only pan/tilt changes.
		if (CameraZoomField) CameraZoomField->SetText(FText::FromString(TSAVUnits::Number(ContextCamera->ZoomNormalized,7)));
		if (CameraFocalLengthField) CameraFocalLengthField->SetText(FText::FromString(TSAVUnits::Number(ContextCamera->FocalLengthMm/(TSAVUnits::Feet()?25.4:1.),7)));
	}
	CommitContextState(ContextCamera, Before, NSLOCTEXT("TSAVPreVis", "FocalLengthCommand", "Change Focal Length"));
}

void UTSAVMainWidget::CameraApertureCommitted(const FText& Text, ETextCommit::Type)
{
	if (!ContextCamera) { return; }
	const FString Before = ContextCamera->CaptureTSAVState();
	ContextCamera->SetLens(ContextCamera->FocalLengthMm, FCString::Atof(*Text.ToString()), ContextCamera->FocusDistanceCm);
	CommitContextState(ContextCamera, Before, NSLOCTEXT("TSAVPreVis", "ApertureCommand", "Change Aperture"));
}

void UTSAVMainWidget::CameraFocusCommitted(const FText& Text, ETextCommit::Type)
{
	if (!ContextCamera) { return; }
	const FString Before = ContextCamera->CaptureTSAVState();
	ContextCamera->SetLens(ContextCamera->FocalLengthMm, ContextCamera->Aperture, TSAVUnits::ToCm(FCString::Atod(*Text.ToString())));
	CommitContextState(ContextCamera, Before, NSLOCTEXT("TSAVPreVis", "FocusCommand", "Change Focus Distance"));
}

void UTSAVMainWidget::CameraViscaIpCommitted(const FText& Text, ETextCommit::Type)
{
	if (!ContextCamera) { return; }
	const FString Before = ContextCamera->CaptureTSAVState();
	ContextCamera->ViscaIpAddress = Text.ToString();
	CommitContextState(ContextCamera, Before, NSLOCTEXT("TSAVPreVis", "ViscaIpCommand", "Change VISCA Address"));
}

void UTSAVMainWidget::CameraViscaPortCommitted(const FText& Text, ETextCommit::Type)
{
	if (!ContextCamera) { return; }
	const FString Before = ContextCamera->CaptureTSAVState();
	ContextCamera->ViscaPort = FMath::Clamp(FCString::Atoi(*Text.ToString()), 1, 65535);
	CommitContextState(ContextCamera, Before, NSLOCTEXT("TSAVPreVis", "ViscaPortCommand", "Change VISCA Port"));
}

void UTSAVMainWidget::CameraToggleViscaClicked()
{
	if (!ContextCamera) { return; }
	const FString Before = ContextCamera->CaptureTSAVState();
	ContextCamera->bEnableViscaOverIp = !ContextCamera->bEnableViscaOverIp;
	CommitContextState(ContextCamera, Before, NSLOCTEXT("TSAVPreVis", "ToggleViscaCommand", "Toggle VISCA Output"));
	BuildContextTools(ContextCamera);
}

void UTSAVMainWidget::CameraApplyPtzClicked()
{
	if (!ContextCamera) { return; }
	const FString Before = ContextCamera->CaptureTSAVState();
	if (CameraViscaIpField) { ContextCamera->ViscaIpAddress = CameraViscaIpField->GetText().ToString(); }
	if (CameraViscaPortField) { ContextCamera->ViscaPort = FMath::Clamp(FCString::Atoi(*CameraViscaPortField->GetText().ToString()), 1, 65535); }
	const float Pan = CameraPanField ? FCString::Atof(*CameraPanField->GetText().ToString()) : ContextCamera->PanDegrees;
	const float Tilt = CameraTiltField ? FCString::Atof(*CameraTiltField->GetText().ToString()) : ContextCamera->TiltDegrees;
	const float Zoom = CameraZoomField ? FCString::Atof(*CameraZoomField->GetText().ToString()) : ContextCamera->ZoomNormalized;
	ContextCamera->ApplyPTZ(Pan, Tilt, Zoom, true);
	CommitContextState(ContextCamera, Before, NSLOCTEXT("TSAVPreVis", "ApplyPtzCommand", "Apply PTZ"));
	BuildContextTools(ContextCamera);
}

void UTSAVMainWidget::CameraViscaHomeClicked() { if (ContextCamera) { ContextCamera->SendViscaHome(); } }
void UTSAVMainWidget::CameraViscaStopClicked() { if (ContextCamera) { ContextCamera->SendViscaStop(); } }
void UTSAVMainWidget::CameraViewThroughClicked() { if (ContextCamera) { if (ATSAVPlayerController* Controller = Cast<ATSAVPlayerController>(GetOwningPlayer())) { Controller->ViewThroughCamera(ContextCamera); } } }
void UTSAVMainWidget::CameraReturnToEditorClicked() { if (ATSAVPlayerController* Controller = Cast<ATSAVPlayerController>(GetOwningPlayer())) { Controller->ReturnToEditorCamera(); } }

FText UTSAVMainWidget::GetModeText(const ETSAVAppMode Mode)
{
	if (const UEnum* ModeEnum = StaticEnum<ETSAVAppMode>())
	{
		return ModeEnum->GetDisplayNameTextByValue(static_cast<int64>(Mode));
	}
	return NSLOCTEXT("TSAVPreVis", "UnknownMode", "Unknown");
}

void UTSAVMainWidget::UnitsChanged()
{
    if(UnitCaption)UnitCaption->SetText(FText::FromString(TSAVUnits::Feet()?TEXT("Units / ft + lb"):TEXT("Units / metric")));
    if(LocationCaption)LocationCaption->SetText(FText::FromString(FString::Printf(TEXT("POSITION (%s)     X  /  Y  /  HEIGHT"),TSAVUnits::DistanceUnit())));
    // Refresh only the displayed controls. Re-selecting would close the active tool or a cable route.
    auto* Actor=TSAVMainWidget::Private::GetSelectedActor(*this);
    UpdateInspector(Actor);
    if(ContextLEDWall||ContextCamera)BuildContextTools(Actor);
}

void UTSAVMainWidget::HandleSelectionChanged(AActor* SelectedActor)
{
	UpdateInspector(SelectedActor);
	RefreshOutliner();
	if(!Workbench)return;
	UWidget* Details=ContextToolPanel.Get();
	if(auto* PC=Cast<ATSAVPlayerController>(GetOwningPlayer()))
	{
		if(auto* Panel=PC->GetLightPanel())
		{
			if(auto* Light=Cast<ATSAVDMXFixture>(SelectedActor);(Light && !Light->IsShowAccessory())||Cast<ATSAVBasicLight>(SelectedActor))
			{
				Panel->Select(SelectedActor);Details=Panel;
			}
			else if(Panel->IsOpen())Panel->Dismiss();
		}
	}
	Workbench->SetDetails(Details);
	Workbench->Inspect(SelectedActor);
}

void UTSAVMainWidget::HandleModeChanged(const ETSAVAppMode NewMode, const ETSAVAppMode PreviousMode)
{
	const FText ModeText = GetModeText(NewMode);
	if (ModeStatusText)
	{
		ModeStatusText->SetText(FText::Format(NSLOCTEXT("TSAVPreVis", "ModeStatusFormat", "{0} MODE"), ModeText.ToUpper()));
	}
	if (InspectorTitleText)
	{
		InspectorTitleText->SetText(FText::Format(NSLOCTEXT("TSAVPreVis", "ModeToolsFormat", "Inspector  /  {0}"), ModeText));
	}
}

void UTSAVMainWidget::HandleCommandObjectChanged(AActor* Actor)
{
	const auto* Player=Cast<ATSAVPlayerController>(GetOwningPlayer());
	if(!Player || !Player->IsDraggingObject()) RefreshOutliner();
	UpdateInspector(TSAVMainWidget::Private::GetSelectedActor(*this));
}

void UTSAVMainWidget::HandleCommandHistoryChanged()
{
	if (!UndoStatusText || !GetGameInstance())
	{
		return;
	}
	const UTSAVCommandSubsystem* Commands = GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	UndoStatusText->SetText(FText::Format(
		NSLOCTEXT("TSAVPreVis", "UndoStatus", "UNDO: {0}   |   REDO: {1}"),
		Commands->CanUndo() ? Commands->GetUndoDescription() : NSLOCTEXT("TSAVPreVis", "None", "None"),
		Commands->CanRedo() ? Commands->GetRedoDescription() : NSLOCTEXT("TSAVPreVis", "None", "None")));
	BuildContextTools(TSAVMainWidget::Private::GetSelectedActor(*this));
}

void UTSAVMainWidget::HandleProjectChanged()
{
	RefreshOutliner();
	RefreshProjectStatus();
	UpdateInspector(TSAVMainWidget::Private::GetSelectedActor(*this));
}

void UTSAVMainWidget::HandleOutlinerActorClicked(AActor* Actor)
{
	if (ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
	{
		LocalPlayer->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActorFromOutliner(Actor);
	}
}

void UTSAVMainWidget::RefreshOutliner()
{
	if (!OutlinerEntries || !GetWorld())
	{
		return;
	}
	using namespace TSAVMainWidget::Private;
	OutlinerEntries->ClearChildren();
	WelcomeTools->ClearChildren();
	const FString Query=ObjectSearch->GetText().ToString().TrimStartAndEnd();
	TArray<UTSAVSceneObjectComponent*> Objects;
	bool bVideo=false,bCamera=false,bLight=false,bScreen=false,bStage=false;
	for(TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		auto* Object=It->FindComponentByClass<UTSAVSceneObjectComponent>();
		if(!Object) continue;
		Objects.Add(Object);
		bVideo |= It->IsA<ATSAVVideoSwitcher>();
		bCamera |= It->IsA<ATSAVCameraActor>();
		bLight |= It->IsA<ATSAVDMXFixture>();
		bScreen |= It->IsA<ATSAVLEDWall>();
		bStage |= Object->ObjectType==ETSAVObjectType::Stage;
	}
	auto Heading=[&](const TCHAR* Value)
	{
		WelcomeTools->AddChildToVerticalBox(CreateText(*WidgetTree,FText::FromString(Value),10,AccentColor))
			->SetPadding(FMargin(0,16,0,6));
	};
	auto Go=[&](const TCHAR* Value,ETSAVMenuAction Action, bool bPrimary=false)
	{
		auto* Button=ActionButton(Value,Action,bPrimary);
		auto* Caption=CastChecked<UTextBlock>(Button->GetContent());
		Caption->SetJustification(ETextJustify::Left);
		TSAVPanel::Button(*Button,bPrimary?TSAVDialog::Action:TSAVDialog::Surface,FMargin(12,9),HAlign_Fill);
		WelcomeTools->AddChildToVerticalBox(Button)->SetPadding(FMargin(0,3));
	};
	if(Objects.IsEmpty())
	{
		Heading(TEXT("START A PROJECT"));
		Go(TEXT("First event  /  Guided tour"),ETSAVMenuAction::FirstEvent66,true);
		Go(TEXT("Build a complete event"),ETSAVMenuAction::GuidedEvent);
		Go(TEXT("Open a saved project"),ETSAVMenuAction::LoadProject);
	}
	else
	{
		Heading(TEXT("REVIEW YOUR EVENT"));
		Go(TEXT("See the audience view"),ETSAVMenuAction::Audience,true);
		if(bStage) Go(TEXT("Inspect the stage"),ETSAVMenuAction::FocusStage);
		if(bLight) Go(TEXT("Adjust a light"),ETSAVMenuAction::SelectLights);
		if(bScreen) Go(TEXT("Edit an LED screen"),ETSAVMenuAction::SelectScreen);
		if(bCamera) Go(TEXT("Check a camera"),ETSAVMenuAction::SelectCamera);
		if(bVideo) Go(TEXT("Route video to screens"),ETSAVMenuAction::SelectSwitcher);
		Go(TEXT("Connect cables"),ETSAVMenuAction::CableTool);
		Go(TEXT("Save this project"),ETSAVMenuAction::SaveProject);
	}
	Heading(TEXT("VIEWPORT SHORTCUTS"));
	auto Shortcut=[&](const TCHAR* Key, const TCHAR* Help)
	{
		auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();
		auto* KeyBox=WidgetTree->ConstructWidget<USizeBox>();
		KeyBox->SetWidthOverride(82);
		KeyBox->SetContent(CreateText(*WidgetTree,FText::FromString(Key),10,PrimaryTextColor));
		Row->AddChildToHorizontalBox(KeyBox);
		auto* Description=CreateText(*WidgetTree,FText::FromString(Help),10,MutedTextColor,false);
		Description->SetAutoWrapText(true);
		Row->AddChildToHorizontalBox(Description)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		WelcomeTools->AddChildToVerticalBox(Row)->SetPadding(FMargin(0,5));
	};
	const auto& Keys=FTSAVViewerPreferences::Get();
	using K=ETSAVViewerKey;
	Shortcut(*Keys.Label(K::Home),TEXT("Fit the whole room"));
	Shortcut(*Keys.Label(K::Frame),TEXT("Focus on selection"));
	Shortcut(TEXT("Wheel"),TEXT("Zoom in place. Hold Shift for finer steps."));
	Shortcut(TEXT("Ctrl + 0"),TEXT("Reset the lens"));
	Shortcut(TEXT("Shift + drag"),TEXT("Add lights to the selection"));
	Shortcut(TEXT("Right mouse"),*FString::Printf(TEXT("Fly with %s %s %s %s. Use %s and %s for height."),
		*Keys.Label(K::Forward),*Keys.Label(K::Left),*Keys.Label(K::Back),*Keys.Label(K::Right),*Keys.Label(K::Lower),*Keys.Label(K::Raise)));
	Objects.StableSort([](const UTSAVSceneObjectComponent& A,const UTSAVSceneObjectComponent& B)
	{
		if (A.ObjectType==ETSAVObjectType::Camera && B.ObjectType==A.ObjectType)
			return UE::ComparisonUtility::CompareNaturalOrder(A.DisplayName.ToString(),B.DisplayName.ToString())<0;
		return static_cast<int32>(A.ObjectType)<static_cast<int32>(B.ObjectType);
	});
	const auto* Selection=GetOwningLocalPlayer()?GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
	FString Group;
	UTextBlock* GroupCount=nullptr;
	int32 VisibleInGroup=0;
	for(auto* Item:Objects)
	{
		const FString Category=Item->ObjectType==ETSAVObjectType::Fixture ? TEXT("Lighting") :
			StaticEnum<ETSAVObjectType>()->GetNameStringByValue(int64(Item->ObjectType));
		FString Label=Item->DisplayName.IsEmpty()?Item->GetOwner()->GetName():Item->DisplayName.ToString();
		if(!Query.IsEmpty() && !Label.Contains(Query) && !Category.Contains(Query)) continue;
		if(!GroupCount || Category!=Group)
		{
			if(GroupCount) GroupCount->SetText(FText::AsNumber(VisibleInGroup));
			Group=Category;
			VisibleInGroup=0;
			auto* Header=WidgetTree->ConstructWidget<UHorizontalBox>();
			auto* Title=CreateText(*WidgetTree,FText::FromString(FName::NameToDisplayString(Group,false).ToUpper()),10,AccentColor);
			Header->AddChildToHorizontalBox(Title)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			GroupCount=CreateText(*WidgetTree,FText::GetEmpty(),10,MutedTextColor);
			Header->AddChildToHorizontalBox(GroupCount);
			OutlinerEntries->AddChildToVerticalBox(Header)->SetPadding(FMargin(0,10,4,4));
		}
		++VisibleInGroup;
		if(!Item->bVisible) Label+=TEXT("  (hidden)");
		if(Item->bLocked) Label+=TEXT("  (locked)");
		auto* Button=WidgetTree->ConstructWidget<UTSAVOutlinerButton>();
		const bool bSelected=Selection && Selection->IsSelected(Item->GetOwner());
		auto* Caption=CreateText(*WidgetTree,FText::FromString(Label),11,
			bSelected||Item->bVisible ? PrimaryTextColor : MutedTextColor,bSelected);
		Caption->SetAutoWrapText(true);
		Button->SetContent(Caption);
		TSAVPanel::Button(*Button,bSelected?TSAVDialog::Action:ListColor,FMargin(9,5),HAlign_Fill);
		Button->InitializeForActor(Item->GetOwner());
		Button->OnActorClicked.AddUniqueDynamic(this,&UTSAVMainWidget::HandleOutlinerActorClicked);
		OutlinerEntries->AddChildToVerticalBox(Button)->SetPadding(FMargin(0,1));
	}
	if(GroupCount) GroupCount->SetText(FText::AsNumber(VisibleInGroup));
	else OutlinerEntries->AddChildToVerticalBox(CreateText(*WidgetTree,
		FText::FromString(Objects.IsEmpty()?TEXT("No objects yet"):TEXT("No matching objects")),11,MutedTextColor));

}

void UTSAVMainWidget::RefreshProjectStatus()
{
	if (!ProjectStatusText || !GetGameInstance())
	{
		return;
	}
	const UTSAVProjectSubsystem* Project = GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
	ProjectStatusText->SetText(FText::FromString(Project->GetProjectName().Left(48)+(Project->IsDirty()?TEXT("   /   Unsaved changes"):
		Project->GetCurrentProjectPath().IsEmpty()?TEXT("   /   Not saved"):TEXT("   /   Saved"))));
	ProjectStatusText->SetToolTipText(FText::FromString(Project->GetCurrentProjectPath()));
	HandleCommandHistoryChanged();
}

void UTSAVMainWidget::NewProjectClicked() { UTSAVProjectBrowserWidget::Open(GetOwningPlayer(),ETSAVProjectAction::New); }
void UTSAVMainWidget::SaveProjectClicked() { UTSAVProjectBrowserWidget::Open(GetOwningPlayer(),ETSAVProjectAction::Save); }
void UTSAVMainWidget::LoadProjectClicked() { UTSAVProjectBrowserWidget::Open(GetOwningPlayer(),ETSAVProjectAction::Browse); }

void UTSAVMainWidget::AddCubeClicked()
{
	if (!GetGameInstance() || !GetWorld()) { return; }
	const FVector Location = GetOwningPlayer() && GetOwningPlayer()->PlayerCameraManager
		? GetOwningPlayer()->PlayerCameraManager->GetCameraLocation() + GetOwningPlayer()->PlayerCameraManager->GetCameraRotation().Vector() * 500.0f
		: FVector(0.0f, 0.0f, 50.0f);
	AActor* Actor = GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->SpawnSceneObject(
		GetWorld(), FTransform(FRotator::ZeroRotator, Location), NSLOCTEXT("TSAVPreVis", "NewSceneCube", "Scene Cube"));
	if (Actor && GetOwningLocalPlayer()) { GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActor(Actor); }
}

void UTSAVMainWidget::UndoClicked()
{
	if (GetGameInstance()) { GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->Undo(); }
}

void UTSAVMainWidget::RedoClicked()
{
	if (GetGameInstance()) { GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->Redo(); }
}

void UTSAVMainWidget::DeleteClicked()
{
	if(auto* PC=Cast<ATSAVPlayerController>(GetOwningPlayer()))PC->DeleteSelected();
}

void UTSAVMainWidget::DuplicateClicked()
{
	if(auto* PC=Cast<ATSAVPlayerController>(GetOwningPlayer()))PC->DuplicateSelected();
}

void UTSAVMainWidget::ToggleLockedClicked()
{
	AActor* Actor = TSAVMainWidget::Private::GetSelectedActor(*this);
	const UTSAVSceneObjectComponent* SceneObject = Actor ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
	if (SceneObject && GetGameInstance()) { GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->SetLocked(Actor, !SceneObject->bLocked); }
}

void UTSAVMainWidget::ToggleVisibleClicked()
{
	AActor* Actor = TSAVMainWidget::Private::GetSelectedActor(*this);
	const UTSAVSceneObjectComponent* SceneObject = Actor ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
	if (SceneObject && GetGameInstance()) { GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->SetVisible(Actor, !SceneObject->bVisible); }
}

void UTSAVMainWidget::NameCommitted(const FText& Text, const ETextCommit::Type CommitMethod)
{
	if (GetGameInstance()) { GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->SetDisplayName(TSAVMainWidget::Private::GetSelectedActor(*this), Text); }
}

void UTSAVMainWidget::CommitTransformValue(const int32 GroupIndex, const int32 AxisIndex, const FText& Text)
{
	AActor* Actor = TSAVMainWidget::Private::GetSelectedActor(*this);
	if (!Actor || !GetGameInstance() || GroupIndex < 0 || GroupIndex > 2 || AxisIndex < 0 || AxisIndex > 2)
	{
		return;
	}
	FTransform Transform = Actor->GetActorTransform();
	const FRotator Angles=Transform.Rotator();
	const double Start=GroupIndex==0 ? TSAVUnits::ToDisplay(Transform.GetLocation()[AxisIndex]) :
		GroupIndex==2 ? Transform.GetScale3D()[AxisIndex] : AxisIndex==0 ? Angles.Pitch : AxisIndex==1 ? Angles.Yaw : Angles.Roll;
	double Value=0;
	if(!TSAVCalc::Evaluate(Text.ToString(),Start,Value) || FMath::Abs(Value)>1.e7 || (GroupIndex==2 && Value<.01))
	{
		UpdateInspector(Actor);
		InspectorBodyText->SetText(FText::FromString(TEXT("Enter a number. Scale must be at least 0.01.")));
		return;
	}
	if (GroupIndex == 0)
	{
		FVector Location = Transform.GetLocation(); if(Text.ToString()==TSAVUnits::Number(TSAVUnits::ToDisplay(Location[AxisIndex]),5))return;
		Location[AxisIndex] = TSAVUnits::ToCm(Value); Transform.SetLocation(Location);
	}
	else if (GroupIndex == 1)
	{
		FRotator Rotation = Transform.Rotator();
		if (AxisIndex == 0) { Rotation.Pitch = Value; } else if (AxisIndex == 1) { Rotation.Yaw = Value; } else { Rotation.Roll = Value; }
		Transform.SetRotation(Rotation.Quaternion());
	}
	else
	{
		FVector Scale = Transform.GetScale3D(); Scale[AxisIndex] = FMath::Max(Value, 0.01); Transform.SetScale3D(Scale);
	}
	GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>()->SetSelectionTransform(Actor, Transform, NSLOCTEXT("TSAVPreVis", "InspectorTransformCommand", "Edit Transform"));
	UpdateInspector(Actor);
	if (!Actor->GetActorTransform().Equals(Transform))
	{
		InspectorBodyText->SetText(FText::FromString(TEXT("Placement limited. Check the selected room surfaces and object locks.")));
	}
}

void UTSAVMainWidget::LocationXCommitted(const FText& Text, ETextCommit::Type) { CommitTransformValue(0, 0, Text); }
void UTSAVMainWidget::LocationYCommitted(const FText& Text, ETextCommit::Type) { CommitTransformValue(0, 1, Text); }
void UTSAVMainWidget::LocationZCommitted(const FText& Text, ETextCommit::Type) { CommitTransformValue(0, 2, Text); }
void UTSAVMainWidget::RotationPitchCommitted(const FText& Text, ETextCommit::Type) { CommitTransformValue(1, 0, Text); }
void UTSAVMainWidget::RotationYawCommitted(const FText& Text, ETextCommit::Type) { CommitTransformValue(1, 1, Text); }
void UTSAVMainWidget::RotationRollCommitted(const FText& Text, ETextCommit::Type) { CommitTransformValue(1, 2, Text); }
void UTSAVMainWidget::ScaleXCommitted(const FText& Text, ETextCommit::Type) { CommitTransformValue(2, 0, Text); }
void UTSAVMainWidget::ScaleYCommitted(const FText& Text, ETextCommit::Type) { CommitTransformValue(2, 1, Text); }
void UTSAVMainWidget::ScaleZCommitted(const FText& Text, ETextCommit::Type) { CommitTransformValue(2, 2, Text); }

void UTSAVMainWidget::SelectModeClicked() { SetAppMode(ETSAVAppMode::Select); }
void UTSAVMainWidget::VenueModeClicked() { SetAppMode(ETSAVAppMode::Venue); }
void UTSAVMainWidget::StageModeClicked() { SetAppMode(ETSAVAppMode::Stage); }
void UTSAVMainWidget::TrussModeClicked() { SetAppMode(ETSAVAppMode::Truss); }
void UTSAVMainWidget::LightingModeClicked() { SetAppMode(ETSAVAppMode::Lighting); }
void UTSAVMainWidget::LEDModeClicked() { SetAppMode(ETSAVAppMode::LED); }
void UTSAVMainWidget::CameraModeClicked() { SetAppMode(ETSAVAppMode::Camera); }
void UTSAVMainWidget::VideoModeClicked() { SetAppMode(ETSAVAppMode::Video); }
void UTSAVMainWidget::CharactersModeClicked() { SetAppMode(ETSAVAppMode::Characters); }
void UTSAVMainWidget::WalkthroughModeClicked() { SetAppMode(ETSAVAppMode::Walkthrough); }

void UTSAVMainWidget::OutsideMenu() { HideMenu(); }
void UTSAVMainWidget::FilterScene(const FText&) { RefreshOutliner(); }

bool UTSAVMainWidget::IsModalOpen() const
{
	return TSAVLightGuide67::IsOpen(GetWorld()) || UTSAVSwitcherWidget::IsOpeningGuideOpen(GetWorld()) ||
		IsSettingsOpen() || (CurrentTool.IsValid() && CurrentTool->IsInViewport() && CurrentTool->IsVisible()) ||
		(LEDWallConfiguratorScreen && LEDWallConfiguratorScreen->IsInViewport()) ||
		(!bFloatingPicker && FixtureBrowserLayer && FixtureBrowserLayer->GetVisibility()==ESlateVisibility::Visible) ||
		OpenMenu!=ETSAVTopMenu::None || UTSAVProjectBrowserWidget::IsOpen(GetOwningPlayer());
}

void UTSAVMainWidget::OpenVideoPanel(ATSAVVideoSwitcher* Router,ETSAVMenuAction Page)
{
	if (!IsValid(Router) || IsSettingsOpen()) return;
	for (auto It=VideoSelections.CreateIterator();It;++It)
		if (!It.Key().IsValid()) It.RemoveCurrent();
	auto& Selection=VideoSelections.FindOrAdd(Router);
	if (!Selection) Selection=MakeShared<FTSAVCameraSelection>();
	auto Open=[this,Router,&Selection](auto* Panel)
	{
		if (!Panel) return;
		Panel->Router=Router;
		Panel->Main=this;
		Panel->Selection=Selection;
		// In a single viewport replace the current video page. Workbench
		// windows retain each page in its own detachable tab.
		if (auto* Old=CurrentTool.Get(); Old && Old->IsInViewport() &&
			(Old->IsA<UTSAVSwitcherWidget>() || Old->IsA<UTSAVMultiviewWidget>() || Old->IsA<UTSAVCameraControlWidget>()))
			Old->RemoveFromParent();
		OpenTool(Panel);
	};
	if (Page==ETSAVMenuAction::Multiview) Open(CreateWidget<UTSAVMultiviewWidget>(GetOwningPlayer()));
	else if (Page==ETSAVMenuAction::CameraControl) Open(CreateWidget<UTSAVCameraControlWidget>(GetOwningPlayer()));
	else Open(CreateWidget<UTSAVSwitcherWidget>(GetOwningPlayer()));
}

void UTSAVMainWidget::OpenTool(UUserWidget* Tool)
{
	if(Tool)
	{
		if(Workbench && !Tool->IsA<UTSAVEventWidget>() && !Tool->IsA<UTSAVProjectBrowserWidget>() && Workbench->OpenTool(Tool))return;
		CurrentTool=Tool;
		Tool->AddToViewport(200);
	}
}

void UTSAVMainWidget::ShowEventSetup()
{
	if(CurrentTool.IsValid() && CurrentTool->IsInViewport()) return;
	SetAppMode(ETSAVAppMode::Select);
	if(ObjectSearch) ObjectSearch->SetText(FText::GetEmpty());
	OpenTool(CreateWidget<UTSAVEventWidget>(GetOwningPlayer()));
}

void UTSAVMainWidget::RefreshShortcutLabels()
{
	const auto& Keys=FTSAVViewerPreferences::Get();
	using K=ETSAVViewerKey;
	if(ViewportHint) ViewportHint->SetText(FText::FromString(FString::Printf(
		TEXT("Wheel zoom   |   Ctrl+0 reset lens   |   Middle drag pan   |   Alt+drag orbit   |   %s focus"),*Keys.Label(K::Frame))));
	auto Tip=[&](ETSAVMenuAction Action,K Id){
		if(auto* B=TransformButtons.FindRef(Action).Get())
			B->SetToolTipText(FText::FromString(FString::Printf(TEXT("%s (%s%s)"),Keys.Title(Id),
				Id==K::Duplicate?TEXT("Ctrl+"):TEXT(""),*Keys.Label(Id))));
	};
	Tip(ETSAVMenuAction::TranslateTool,K::Translate);
	Tip(ETSAVMenuAction::RotateTool,K::Rotate);
	Tip(ETSAVMenuAction::ScaleTool,K::Scale);
	Tip(ETSAVMenuAction::DuplicateSelection,K::Duplicate);
}

void UTSAVMainWidget::RefreshTransformButtons()
{
	const auto* Player=Cast<ATSAVPlayerController>(GetOwningPlayer());
	if(!Player) return;
	const ETSAVTransformMode Mode=Player->GetTransformTool();
	const auto Active=Mode==ETSAVTransformMode::Rotate ? ETSAVMenuAction::RotateTool :
		Mode==ETSAVTransformMode::Scale ? ETSAVMenuAction::ScaleTool : ETSAVMenuAction::TranslateTool;
	for (const auto& Entry:TransformButtons)
	{
		if(auto* Button=Entry.Value.Get())
		{
			const auto Tint=Entry.Key==Active ? TSAVDialog::Action : TSAVDialog::Surface;
			if(Button->GetBackgroundColor()!=Tint) Button->SetBackgroundColor(Tint);
		}
	}
}

void UTSAVMainWidget::NativeTick(const FGeometry& Geometry,float DeltaSeconds)
{
    Super::NativeTick(Geometry,DeltaSeconds);
    HintDelay-=DeltaSeconds;
    if(HintDelay>0||!ViewportHint||!GetGameInstance())return;
    HintDelay=.1f;
	RefreshTransformButtons();
	if(OpenMenu!=ETSAVTopMenu::None && MenuPopupSlot) LayoutMenu(MenuPopupSlot->GetOffsets().Left);
	// Keep object selection accessible even when a floating window is short.
	if(QuickToolsBox)
	{
		const float Limit=FMath::Clamp(float(Geometry.GetLocalSize().Y)*.44f,100.f,500.f);
		if(!FMath::IsNearlyEqual(QuickToolsBox->GetMaxDesiredHeight(),Limit))
			QuickToolsBox->SetMaxDesiredHeight(Limit);
	}
	const auto* LightingShow=ATSAVLightingShow::Find(GetWorld());
	const bool bBlind=LightingShow&&LightingShow->IsBlind();
	if (auto* Policy=UTSAVOutputPolicy::Find(this);Policy && OutputStatus)
	{
		auto* Caption=CastChecked<UTextBlock>(OutputStatus->GetContent());
		const TCHAR* Title=Policy->All()?TEXT("PRIVATE"):Policy->Any()?TEXT("PARTIAL LOCK"):TEXT("Outputs");
		if (Caption->GetText().ToString()!=Title)
		{
			Caption->SetText(FText::FromString(Title));
			OutputStatus->SetBackgroundColor(Policy->All()?TSAVDialog::Action:Policy->Any()?TSAVDialog::Danger:TSAVDialog::Surface);
		}
	}
	if(BlindStatus)BlindStatus->SetVisibility(bBlind?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
    if(auto* Out=GetWorld()->GetSubsystem<UTSAVArtNetOutput>();Out&&ArtNetStatus&&ArtNetText&&ArtNetDark)
    {
        const int32 State=Out->Sending()?(Out->IsDark()?2:bBlind?4:1):(!Out->Message().IsEmpty()?3:0);
        if(State!=LastArtState)
        {
            LastArtState=State;
            ArtNetStatus->SetVisibility(State?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
            const bool bLit=State==1||State==4;
            ArtNetDark->SetVisibility(bLit?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
            ArtNetStatus->SetBackgroundColor(bLit?FLinearColor(.62f,.03f,.03f):FLinearColor(.58f,.22f,.015f));
            ArtNetText->SetText(FText::FromString(State==1?TEXT("Art-Net LIVE"):State==2?TEXT("Art-Net DARK"):State==4?TEXT("Art-Net HELD"):TEXT("Check Art-Net")));
        }
    }
    auto* Cable=GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>();
    if(Cable&&Cable->IsRouting())
    {
        bWireHint=true;
        ViewportHint->SetText(FText::FromString(Cable->ViewportStatus()));
    }
    else if(bWireHint)
    {
        bWireHint=false;
        ViewportHint->SetText(NSLOCTEXT("TSAVPreVis", "ViewportHint", "Wheel zoom   |   Ctrl+0 reset lens   |   Middle drag pan   |   Alt+drag orbit   |   F focus"));
    }
}

void UTSAVMainWidget::ReportExport(const FString& Message)
{
	if(!ViewportHint || !GetWorld()) return;
	ViewportHint->SetText(FText::FromString(Message));
	GetWorld()->GetTimerManager().SetTimer(ExportNotice,FTimerDelegate::CreateWeakLambda(this,[this]
	{
		ViewportHint->SetText(NSLOCTEXT("TSAVPreVis", "ViewportHint", "Wheel zoom   |   Ctrl+0 reset lens   |   Middle drag pan   |   Alt+drag orbit   |   F focus"));
	}),5.f,false);
}

void UTSAVMainWidget::FinishExport()
{
	FScreenshotRequest::OnScreenshotRequestProcessed().RemoveAll(this);
	const bool bSuccess=IFileManager::Get().FileSize(*PendingImage)>0;
	ReportExport(bSuccess?TEXT("Image saved. Choose View > Open image folder to see it."):TEXT("Could not save this image. Check the image folder."));
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_IMAGE_%s %s"),bSuccess?TEXT("SAVED"):TEXT("FAILED"),*PendingImage);
	PendingImage.Reset();
}

void UTSAVMainWidget::SetPresentation(bool bEnabled)
{
	HideMenu();
	bPresenting=bEnabled;
	if(bEnabled && GetOwningLocalPlayer()) GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>()->ClearSelection();
	for(auto& Widget:EditingWidgets) Widget->SetVisibility(bEnabled?ESlateVisibility::Collapsed:ESlateVisibility::Visible);
	EditingWidgets.Last()->SetVisibility(bEnabled?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
	ExitPresentation->SetVisibility(bEnabled?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
}

void UTSAVMainWidget::UpdateCableToggle(UTSAVMenuButton& Button,UTextBlock& Caption,bool bMenu) const
{
	const auto* Planner=GetGameInstance()?GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>():nullptr;
	const bool bOn=Planner && Planner->IsCableOverlayVisible();
	Caption.SetText(FText::FromString(bMenu
		? (bOn?TEXT("3D cable visibility     ON"):TEXT("3D cable visibility     OFF"))
		: (bOn?TEXT("Cables ON"):TEXT("Cables OFF"))));
	Button.SetBackgroundColor(bOn?TSAVDialog::Action:TSAVDialog::Surface);
	Button.SetToolTipText(FText::FromString(bOn?TEXT("Hide cable paths in the 3D editor. Keep the current drawing preview.")
		:TEXT("Show cable paths in the 3D editor.")));
}

UTSAVMenuButton* UTSAVMainWidget::ActionButton(const FString& Text, ETSAVMenuAction Action, bool bPrimary)
{
	using namespace TSAVMainWidget::Private;
	auto* Button=WidgetTree->ConstructWidget<UTSAVMenuButton>();
	Button->InitializeForAction(Action);
	Button->OnActionClicked.AddUniqueDynamic(this,&UTSAVMainWidget::HandleMenuActionClicked);
	auto* Caption=CreateText(*WidgetTree,FText::FromString(Text),Action==ETSAVMenuAction::CameraControl ? 10 : 11,PrimaryTextColor);
	Button->SetContent(Caption);
	TSAVPanel::Button(*Button,bPrimary?TSAVDialog::Action:TSAVDialog::Surface,
		FMargin(Action==ETSAVMenuAction::CameraControl ? 3 : 7,6),HAlign_Fill);
	if(Action==ETSAVMenuAction::EditShow)
		Button->SetToolTipText(FText::FromString(TEXT("Reopen the show builder to update this event.")));
	if(Action==ETSAVMenuAction::ArtNetOutput) ArtNetText=Caption;
    if(Action==ETSAVMenuAction::ToggleUnits)
    {
        UnitCaption=Caption;
        Button->SetToolTipText(FText::FromString(TEXT("Switch the whole app between feet, inches and pounds or metric units.")));
    }
	Caption->SetJustification(ETextJustify::Center);
	Caption->SetAutoWrapText(true);
	if(Action==ETSAVMenuAction::CableOverlay)
	{
		Caption->SetMinDesiredWidth(75);
		CableToggle=Button;
		CableCaption=Caption;
		UpdateCableToggle(*Button,*Caption,false);
	}
	return Button;
}

void UTSAVMainWidget::AddQuickTools(UVerticalBox* Parent)
{
	using namespace TSAVMainWidget::Private;
	auto* Header=WidgetTree->ConstructWidget<UHorizontalBox>();
	auto* Title=Header->AddChildToHorizontalBox(CreateText(*WidgetTree,FText::FromString(TEXT("Quick tools")),13,PrimaryTextColor));
	Title->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Title->SetVerticalAlignment(VAlign_Center);
	auto* Launch=ActionButton(TEXT("All tools"),ETSAVMenuAction::QuickTools,true);
	Launch->SetToolTipText(FText::FromString(TEXT("Open the Quick tools window")));
	Header->AddChildToHorizontalBox(Launch);
	Parent->AddChildToVerticalBox(Header)->SetPadding(FMargin(0,4,0,8));

	QuickToolsBox=WidgetTree->ConstructWidget<USizeBox>();
	QuickToolsBox->SetMaxDesiredHeight(430);
	Parent->AddChildToVerticalBox(QuickToolsBox);
	auto* Scroll=WidgetTree->ConstructWidget<UScrollBox>();
	TSAVPanel::Scroll(*Scroll);
	QuickToolsBox->SetContent(Scroll);
	auto* List=WidgetTree->ConstructWidget<UVerticalBox>();
	Scroll->AddChild(List);
	auto Row=[&](const TCHAR* Left,ETSAVMenuAction A,const TCHAR* Right,ETSAVMenuAction B)
	{
		auto* Buttons=WidgetTree->ConstructWidget<UHorizontalBox>();
		List->AddChildToVerticalBox(Buttons)->SetPadding(FMargin(0,0,0,5));
		AddCell(*Buttons,ActionButton(Left,A));
		AddCell(*Buttons,ActionButton(Right,B));
	};
	auto Console=[&](const TCHAR* TitleText,ETSAVMenuAction Action)
	{
		auto* Button=ActionButton(TitleText,Action);
		auto* RowContent=WidgetTree->ConstructWidget<UHorizontalBox>();
		auto* Caption=CreateText(*WidgetTree,FText::FromString(TitleText),11,PrimaryTextColor);
		auto* TextSlot=RowContent->AddChildToHorizontalBox(Caption);
		TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		TextSlot->SetVerticalAlignment(VAlign_Center);
		RowContent->AddChildToHorizontalBox(CreateText(*WidgetTree,FText::FromString(TEXT("\u203A")),13,AccentColor))
			->SetVerticalAlignment(VAlign_Center);
		Button->SetContent(RowContent);
		TSAVPanel::Button(*Button,FLinearColor(.017f,.073f,.148f),FMargin(10,5),HAlign_Fill);
		List->AddChildToVerticalBox(Button)->SetPadding(FMargin(0,4,0,5));
	};
	Row(TEXT("Import room"),ETSAVMenuAction::ImportRoom,TEXT("Stage asset"),ETSAVMenuAction::ImportStage);
	Row(TEXT("Stage"),ETSAVMenuAction::AddStageDeck,TEXT("F34 truss"),ETSAVMenuAction::AddTrussSegment);
	Row(TEXT("Drape"),ETSAVMenuAction::AddDrape,TEXT("FOH"),ETSAVMenuAction::AddFOH);
	Console(TEXT("Custom seating"),ETSAVMenuAction::CustomSeating);
	Console(TEXT("Light console"),ETSAVMenuAction::OpenLightConsole);
	Row(TEXT("Add light"),ETSAVMenuAction::AddDMXFixture,TEXT("Light show"),ETSAVMenuAction::OpenLightingShow);
	Console(TEXT("Video switcher"),ETSAVMenuAction::SelectSwitcher);
	Row(TEXT("Camera control"),ETSAVMenuAction::CameraControl,TEXT("Multiview"),ETSAVMenuAction::Multiview);
	Console(TEXT("Timeline  /  Blocking"),ETSAVMenuAction::OpenTimeline);
	Row(TEXT("LED wall"),ETSAVMenuAction::AddLEDWall,TEXT("Camera"),ETSAVMenuAction::AddCamera);
	Row(TEXT("Audio"),ETSAVMenuAction::AudioTool,TEXT("Projection"),ETSAVMenuAction::ProjectionTool);
	Row(TEXT("3D cables"),ETSAVMenuAction::CableTool,TEXT("Cable map"),ETSAVMenuAction::CableMap);
	Row(TEXT("Planner"),ETSAVMenuAction::ShowPlanner,TEXT("Patch CSV"),ETSAVMenuAction::ExportLightPatch);
}

void UTSAVMainWidget::AddFixtureControls(ATSAVDMXFixture* Fixture)
{
	using namespace TSAVMainWidget::Private;
	ContextToolPanel->AddChildToVerticalBox(CreateText(*WidgetTree,FText::FromString(TEXT("LIGHT PREVIEW")),12,AccentColor));
	FixtureNote=CreateText(*WidgetTree,FText::FromString(TEXT("Enter percentages from 0 to 100.")),10,MutedTextColor);
	FixtureNote->SetAutoWrapText(true);
	ContextToolPanel->AddChildToVerticalBox(FixtureNote)->SetPadding(FMargin(0,4));
	if(const auto* Patch=Fixture->GetFixturePatch())
	{
		FixtureNote->SetText(FText::FromString(FString::Printf(TEXT("DMX   %d.%03d   /   %d channels   /   Values in %%"),
			Patch->GetUniverseID(),Patch->GetStartingChannel(),Patch->GetChannelSpan())));
	}
	const auto* Selection=GetOwningLocalPlayer()?GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
	const bool bGroup=Selection && Selection->NumSelected()>1;
	if(bGroup) FixtureNote->SetText(FText::FromString(TEXT("Apply percentages to selected lights. Leave blank to keep individual values.")));
	const auto Values=Fixture->GetAttributeValues();
	const FName Names[]={Fixture->DimmerAttribute,Fixture->PanAttribute,Fixture->TiltAttribute,Fixture->ZoomAttribute};
	const TCHAR* Labels[]={TEXT("Brightness"),TEXT("Pan"),TEXT("Tilt"),TEXT("Zoom")};
	for(int I=0;I<4;++I)
	{
		auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();
		ContextToolPanel->AddChildToVerticalBox(Row)->SetPadding(FMargin(0,2));
		auto* Left=Row->AddChildToHorizontalBox(CreateText(*WidgetTree,FText::FromString(Labels[I]),11,PrimaryTextColor));
		Left->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Left->SetVerticalAlignment(VAlign_Center);
		auto* Field=CreateEditField(*WidgetTree,FText::FromString(bGroup?TEXT("Keep"):TEXT("0 - 100")),bGroup ? ETSAVNumber::Text : ETSAVNumber::Real);
		Field->SetToolTipText(TSAVCalc::Hint());
		LightFields.Add(Field);
		if(!bGroup)Field->SetText(FText::FromString(FString::Printf(TEXT("%.2f"),Values.Map.FindRef(FDMXAttributeName(Names[I]))*100.f)));
		Row->AddChildToHorizontalBox(Field)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Apply light settings"),ETSAVMenuAction::LightApply,true))->SetPadding(FMargin(0,4));
	auto* Colors=WidgetTree->ConstructWidget<UHorizontalBox>();
	ContextToolPanel->AddChildToVerticalBox(Colors);
	for(auto* Item:{ActionButton(TEXT("Warm"),ETSAVMenuAction::LightWarm),ActionButton(TEXT("White"),ETSAVMenuAction::LightWhite),ActionButton(TEXT("Blue"),ETSAVMenuAction::LightBlue)})
		AddCell(*Colors,Item);
	auto* Power=WidgetTree->ConstructWidget<UHorizontalBox>();
	ContextToolPanel->AddChildToVerticalBox(Power)->SetPadding(FMargin(0,4));
	AddCell(*Power,ActionButton(TEXT("Full"),ETSAVMenuAction::LightOn));
	AddCell(*Power,ActionButton(TEXT("Blackout"),ETSAVMenuAction::LightOff));
	ContextToolPanel->AddChildToVerticalBox(ActionButton(TEXT("Open light console"),ETSAVMenuAction::OpenLightConsole));
}

void UTSAVMainWidget::EditFixture(ETSAVMenuAction Action)
{
	auto* Fixture=Cast<ATSAVDMXFixture>(TSAVMainWidget::Private::GetSelectedActor(*this));
	if(!Fixture || LightFields.Num()!=4 || !FixtureNote) return;
	if(auto* Item=Fixture->FindComponentByClass<UTSAVSceneObjectComponent>(); Item && Item->bLocked)
	{
		FixtureNote->SetText(FText::FromString(TEXT("Unlock this light to edit it.")));
		return;
	}
	const FName Keys[]={TEXT("Dimmer"),TEXT("Pan"),TEXT("Tilt"),TEXT("Zoom")};
	TMap<FName,float> Changes;
	TMap<FName,FString> Relative;
	for(int I=0;I<4;++I)
	{
		const FString Field=LightFields[I]->GetText().ToString().TrimStartAndEnd();
		if(Field.IsEmpty())continue;
		TSAVCalc::FExpression Formula;
		if(!TSAVCalc::Parse(Field,Formula) || (!Formula.Op && (Formula.Operand<0 || Formula.Operand>100)))
		{
			FixtureNote->SetText(FText::FromString(TEXT("Use percentages from 0 to 100 or leave a field blank.")));
			return;
		}
		if (Formula.Op) Relative.Add(Keys[I],Field);
		else Changes.Add(Keys[I],float(Formula.Operand*.01));
	}
	TOptional<FLinearColor> Color;
	if(Action==ETSAVMenuAction::LightWarm) Color=FLinearColor(1,.52f,.22f);
	if(Action==ETSAVMenuAction::LightWhite) Color=FLinearColor::White;
	if(Action==ETSAVMenuAction::LightBlue) Color=FLinearColor(.05f,.31f,1);
	if(Action==ETSAVMenuAction::LightOn) Changes.Add(Keys[0],1.f);
	if(Action==ETSAVMenuAction::LightOff) Changes.Add(Keys[0],0.f);
	if(auto* PC=Cast<ATSAVPlayerController>(GetOwningPlayer()))
		if(auto* Panel=PC->GetLightPanel())
		{
			Panel->ApplyQuickLook(Fixture,Changes,Color.IsSet()?&Color.GetValue():nullptr,&Relative);
			if (!Relative.IsEmpty()) BuildContextTools(Fixture);
		}
}

#if !UE_BUILD_SHIPPING
bool UTSAVMainWidget::ValidateWorkspace()
{
	if(!FApp::IsUnattended() || !GetWorld()) return false;
	if(!STSAVMathText::CheckCalculations()) return false;
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_ARITHMETIC_PASS"));
	auto* History=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	auto* Planner=GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>();
	if(!Planner || !CableToggle || !CableCaption || !Planner->IsCableOverlayVisible())return false;
	ViewMenuClicked();
	auto* MenuToggle=Cast<UTSAVMenuButton>(MenuPopupEntries->GetChildAt(0));
	if(!MenuToggle)return false;
	MenuToggle->OnClicked.Broadcast();
	if(Planner->IsCableOverlayVisible() || OpenMenu!=ETSAVTopMenu::None ||
		!CableCaption->GetText().ToString().EndsWith(TEXT("OFF")))return false;
	ViewMenuClicked();
	MenuToggle=Cast<UTSAVMenuButton>(MenuPopupEntries->GetChildAt(0));
	auto* Label=MenuToggle?Cast<UTextBlock>(MenuToggle->GetContent()):nullptr;
	if(!Label || !Label->GetText().ToString().EndsWith(TEXT("OFF")))return false;
	HideMenu();
	CableToggle->OnClicked.Broadcast();
	if(!Planner->IsCableOverlayVisible() || !CableCaption->GetText().ToString().EndsWith(TEXT("ON")))return false;
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CABLE_VIEW_PASS menu=1 toolbar=1"));
	auto* Bar=WidgetTree->FindWidget(TEXT("EditorTitleBar"));
	auto* Controls=Cast<UNativeWidgetHost>(WidgetTree->FindWidget(TEXT("WindowControls")));
	if(!Bar || !Bar->IsVisible() || !Controls || !Controls->GetContent() ||
		Controls->GetContent()->GetChildren()->Num()!=3) return false;
	BuildMenuClicked();
	auto* Edit=Cast<UTSAVMenuButton>(MenuPopupEntries->GetChildAt(0));
	if(!Edit) return false;
	Edit->OnClicked.Broadcast();
	if(!CurrentTool.IsValid() || !CurrentTool->IsA<UTSAVEventWidget>() || !IsModalOpen() || OpenMenu!=ETSAVTopMenu::None) return false;
	CurrentTool->RemoveFromParent();
	SetPresentation(true);
	if(!IsPresenting() || !ExitPresentation->IsVisible() || Bar->IsVisible()) return false;
	SetPresentation(false);
	if(!Bar->IsVisible() || ExitPresentation->IsVisible())return false;
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_WINDOW_BAR_PASS controls=3 present=hidden editShow=1"));
	ExecuteMenuAction(ETSAVMenuAction::AddDMXFixture);
	if(!FixtureCatalog || !IsModalOpen()) return false;
	for (const TCHAR* NonLight : {TEXT("Global_Truss_Global_Truss_F34_Rev1"),TEXT("Martin_Professional_MAC_One_VDO_Grid_Mount_Ring_20260525"),TEXT("User_Test_22_0201")})
	{
		if (const auto* Entry=FixtureCatalog->FindFixture(FName(NonLight)))
		{
			RefreshFixtureBrowser(NonLight);
			if (Entry->IsLightOption() || FixtureBrowserEntries->GetChildrenCount()!=0) return false;
			HandleFixtureOptionClicked(Entry->DefinitionId);
			if (!IsModalOpen()) return false;
		}
	}
	const auto* Model=FixtureCatalog->Fixtures.FindByPredicate([](const FTSAVDMXFixtureDefinition& Entry)
	{
		return Entry.BaseMesh.ToSoftObjectPath().ToString().Contains(TEXT("Maverick_Force_1_Spot"));
	});
	if(!Model) return false;
	RefreshFixtureBrowser(TEXT("maverick spot"));
	if(FixtureBrowserEntries->GetChildrenCount()==0) return false;
	const FName ModelId=Model->DefinitionId;
	HandleFixtureOptionClicked(ModelId);
	auto GetLight=[this]() { return Cast<ATSAVDMXFixture>(TSAVMainWidget::Private::GetSelectedActor(*this)); };
	auto* First=GetLight();
	if(!First || !First->GetFixturePatch() || IsModalOpen() || LightFields.Num()!=4) return false;
	// Copy shares the configurable shortcut strip but never latches as a transform mode.
	if(!QuickToolsBox || !QuickToolsBox->GetContent() || TransformButtons.Num()!=4 ||
		!TransformButtons.FindRef(ETSAVMenuAction::DuplicateSelection).IsValid()) return false;
	for (auto Action:{ETSAVMenuAction::RotateTool,ETSAVMenuAction::ScaleTool,ETSAVMenuAction::TranslateTool})
	{
		auto* Tool=TransformButtons.FindRef(Action).Get();
		if(!Tool) return false;
		Tool->OnClicked.Broadcast();
		RefreshTransformButtons();
		for(const auto& Pair:TransformButtons)
		{
			const auto Expected=Pair.Key==Action ? TSAVDialog::Action : TSAVDialog::Surface;
			if(!Pair.Value.IsValid() || Pair.Value->GetBackgroundColor()!=Expected) return false;
		}
	}
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SIDEBAR_PASS move=1 rotate=1 scale=1"));
	EditFixture(ETSAVMenuAction::LightOff);
	if(!FMath::IsNearlyZero(First->LastDimmerValue)) return false;
	EditFixture(ETSAVMenuAction::LightOn);
	if(!FMath::IsNearlyEqual(First->LastDimmerValue,1.f)) return false;
	LightFields[0]->SetText(FText::FromString(TEXT("(10+5)*3")));
	EditFixture(ETSAVMenuAction::LightBlue);
	if(!FMath::IsNearlyEqual(First->LastDimmerValue,.45f)) return false;
	if(!History->Undo() || !FMath::IsNearlyEqual(First->LastDimmerValue,1.f) || !History->Redo()) return false;
	const FString Transfer=FPaths::ProjectSavedDir()/TEXT("Custom-spot.eppfixtures");
	FString Reason;
	if (!FTSAVFixturePreset::Save(Transfer,{First},Reason) || !FTSAVFixturePreset::Load(Transfer,SharedFixtures,Reason) ||
		SharedFixtures.Num()!=1 || SharedFixtures[0]->Definition!=ModelId.ToString() || SharedFixtures[0]->Mode!=Model->GDTFModeName) return false;
	SharedFixtures[0]->Gain=FLinearColor(.65f,.74f,1.f);
	OpenFixtureBrowser();
	RefreshFixtureBrowser(TEXT("Custom 1"));
	if (!FixtureBrowserEntries->GetChildrenCount()) return false;
	HandleFixtureOptionClicked(TEXT("EPP.Shared.0"));
	auto* Second=GetLight();
	if(!Second || Second==First || !Second->GetFixturePatch() || !First->GetFixturePatch()) return false;
	if (!Second->CalibrationGain.Equals(SharedFixtures[0]->Gain) || Second->FixtureDefinitionId!=ModelId ||
		!FMath::IsNearlyEqual(First->GetPreviewChannel(TEXT("Blue")),Second->GetPreviewChannel(TEXT("Blue")))) return false;
	SharedFixtures.Reset();
	auto* P1=First->GetFixturePatch();
	auto* P2=Second->GetFixturePatch();
	if(P1->GetUniverseID()==P2->GetUniverseID() && P2->GetStartingChannel()<P1->GetStartingChannel()+P1->GetChannelSpan()) return false;
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CUSTOM_PICKER_PASS differentAddress=1 sameModel=1 tuning=1"));
	ToggleLockedClicked();
	DeleteClicked();
	if(!IsValid(Second) || GetLight()!=Second) return false;
	ToggleLockedClicked();
	DeleteClicked();
	if(GetLight() || !History->Undo()) return false;
	ObjectSearch->SetText(FText::FromString(TEXT("lighting")));
	const bool bFiltered=OutlinerEntries->GetChildrenCount()>=3;
	ObjectSearch->SetText(FText::GetEmpty());
	if(!bFiltered) return false;
	OpenFixtureBrowser();
	RefreshFixtureBrowser(TEXT("show pack"));
	if(FixtureBrowserEntries->GetChildrenCount()<1164)return false;
	for(const TCHAR* Kind:{TEXT("Moving"),TEXT("Static"),TEXT("Array"),TEXT("Pixels"),TEXT("Other")})
	{
		const auto* Test=FixtureCatalog->Fixtures.FindByPredicate([&](const FTSAVDMXFixtureDefinition& Entry)
		{
			return Entry.ShowKind==Kind && (Entry.ShowKind!=TEXT("Other") || Entry.bReviewPatch);
		});
		if(!Test)return false;
		HandleFixtureOptionClicked(Test->DefinitionId);
		auto* Added=GetLight();
		if(!Added || Added->FixtureDefinitionId!=Test->DefinitionId || Added->IsShowAccessory()!=(Test->ShowKind==TEXT("Other")) ||
			Added->ProjectsBeam()!=(Test->ShowKind!=TEXT("Other")&&Test->ShowKind!=TEXT("Pixels")) ||
			(Added->GetFixturePatch()!=nullptr)==Test->bReviewPatch)return false;
		if(!History->Undo()||!History->Redo()||!History->Undo())return false;
		if(Test->ShowKind!=TEXT("Other")) OpenFixtureBrowser();
	}
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PACK_PICKER_PASS imported=1164 kinds=5 placement=1 undo=1 redo=1"));
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_WORKSPACE_PASS"));
	return true;
}
#endif
