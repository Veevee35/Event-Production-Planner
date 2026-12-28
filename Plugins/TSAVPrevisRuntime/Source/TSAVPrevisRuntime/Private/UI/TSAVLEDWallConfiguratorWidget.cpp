// Copyright TSAV. All Rights Reserved.

#include "UI/TSAVLEDWallConfiguratorWidget.h"
#include "UI/TSAVMathField.h"
#include "UI/TSAVCalculation.h"
#include "UI/TSAVPixelMap.h"
#include "TSAVPanelStyle.h"
#include "UI/TSAVF34Widget.h"
#include "TSAVDragReview.h"
#include "Core/TSAVUnits.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/NativeWidgetHost.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVPlacement.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "MediaSource.h"
#include "Stage/TSAVStage.h"
#include "Drape/TSAVDrape.h"
#include "Dom/JsonObject.h"
#include "Scene/TSAVEventBuilder.h"
#include "Scene/TSAVBackdrop.h"
#include "Scene/TSAVBackdropWall.h"
#include "TSAVLEDPanelDefinition.h"
#if !UE_BUILD_SHIPPING
#include "Components/InstancedStaticMeshComponent.h"
#include "TSAVLEDPanel.h"
#endif
#include "TSAVPrevisRuntime.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVLEDPanelCellButton.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVLEDWallConfiguratorWidget)

namespace TSAVLEDConfigurator::Private
{
	const FLinearColor BackgroundColor = TSAVDialog::Chrome;
	const FLinearColor PanelColor = TSAVDialog::Panel;
	const FLinearColor RaisedColor = TSAVDialog::Surface;
	const FLinearColor AccentColor(0.04f, 0.62f, 0.86f, 1.0f);
	const FLinearColor PrimaryTextColor(0.88f, 0.92f, 0.96f, 1.0f);
	const FLinearColor MutedTextColor(0.52f, 0.62f, 0.72f, 1.0f);
	const FLinearColor SuccessColor(0.15f, 0.8f, 0.35f, 1.0f);
	const FLinearColor ErrorColor(0.9f, 0.2f, 0.15f, 1.0f);
	const FLinearColor SelectedColor(0.015f, 0.34f, 0.60f);
	constexpr float FTSAVLEDPanelBend::* BendMembers[] = {
		&FTSAVLEDPanelBend::Yaw, &FTSAVLEDPanelBend::Pitch, &FTSAVLEDPanelBend::CurveA, &FTSAVLEDPanelBend::CurveB
	};
	enum EPanelAngle : int32 { PanelYaw, PanelPitch, PanelCurveA, PanelCurveB, PanelCurveTotal, PanelAngleCount };
	constexpr const TCHAR* BendLabels[] = { TEXT("Turn / yaw"), TEXT("Tilt / pitch"), TEXT("Curve A"), TEXT("Curve B"), TEXT("Total curve") };
	static_assert(UE_ARRAY_COUNT(BendMembers) == PanelCurveTotal && UE_ARRAY_COUNT(BendLabels) == PanelAngleCount);

	// Sample the same cabinet centerlines used by the 3D mesh. Each cabinet
	// stays separate so openings and rotated panels are visible in both views.
	class SBendPreview final : public SLeafWidget
	{
		struct FTrace
		{
			TArray<FVector2f> Points;
			bool bSelected = false;
		};
	public:
		SLATE_BEGIN_ARGS(SBendPreview) {} SLATE_END_ARGS()
		void Construct(const FArguments&) {}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100, 76); }
		void Update(const FTSAVLEDShape& Shape, int32 Row, int32 Column, const TArray<bool>& Selected)
		{
			TArray<TArray<FVector2D>> Paths;
			auto Trace = [&](TArray<FTrace>& Lines, bool bPlan)
			{
				Lines.Reset();
				for (int32 I = 0; I < Paths.Num(); ++I)
				{
					if (Paths[I].Num() < 2) continue;
					const int32 Index = bPlan ? Row * Shape.Columns + I : I * Shape.Columns + Column;
					FTrace& Line = Lines.AddDefaulted_GetRef();
					Line.bSelected = Selected.IsValidIndex(Index) && Selected[Index];
					for (const FVector2D& P : Paths[I])
						Line.Points.Add(bPlan ? FVector2f(-P.Y, P.X) : FVector2f(P.X, -P.Y));
				}
			};
			ATSAVLEDWall::TraceRow(Shape, Row, Paths);
			Trace(Plan, true);
			ATSAVLEDWall::TraceColumn(Shape, Column, Paths);
			Trace(Profile, false);
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FVector2f Area(G.GetLocalSize());
			if (Area.X < 80 || Area.Y < 16) return Layer;
			auto Draw = [&](const TArray<FTrace>& Lines, float Start, float Width, FLinearColor Color)
			{
				if (Lines.IsEmpty()) return;
				FBox2f Bounds(ForceInit);
				for (const auto& Line : Lines)
					for (const FVector2f& P : Line.Points) Bounds += P;
				const FVector2f Extent = Bounds.GetSize();
				const float Scale = FMath::Min((Width-14.f)/FMath::Max(.01f,Extent.X), (Area.Y-14.f)/FMath::Max(.01f,Extent.Y));
				for (const auto& Line : Lines)
				{
					auto Points = Line.Points;
					for (auto& P : Points) P = FVector2f(Start + Width*.5f, Area.Y*.5f) + (P - Bounds.GetCenter())*Scale;
					FSlateDrawElement::MakeLines(Out, ++Layer, G.ToPaintGeometry(), MoveTemp(Points), ESlateDrawEffect::None,
						Line.bSelected ? FLinearColor::White : Color, true, Line.bSelected ? 3.5f : 2.5f);
				}
			};
			Draw(Plan, 0.f, Area.X*.73f, AccentColor);
			Draw(Profile, Area.X*.73f, Area.X*.27f, FLinearColor(1.f,.57f,.14f));
			return Layer;
		}
	private:
		TArray<FTrace> Plan, Profile;
	};

	enum EFieldIndex : int32
	{
		WallName,
		PanelWidth,
		PanelHeight,
		PanelDepth,
		PanelResolutionX,
		PanelResolutionY,
		Columns,
		Rows,
		PanelGap,
		Border,
		RoundRadius,
		CabinetWatts,
		PowerFactor,
		SupplyVolts,
		CircuitCountLimit,
		ColumnSeams,
		RowSeams,
		CurvedColumns,
		CurveAnglesA,
		CurveAnglesB,
		FlatRows,
		CanvasWidth,
		CanvasHeight,
		CanvasX,
		CanvasY,
		EmissiveStrength,
		SubpixelStrength,
		FieldCount,
	};

    // Text boxes use the app's units. The draft parser and writer always see
    // the same cm (radius in metres) as the wall model and saved event.
    static bool IsDetail(int32 I)
    {
        return I==PanelWidth||I==PanelHeight||I==PanelDepth||I==PanelGap||I==Border;
    }
    static double Factor(int32 I,bool Imperial)
    {
        if(!Imperial)return 1.;
        return I==RoundRadius?.3048:IsDetail(I)?2.54:1.;
    }
    static FString UnitsLabel(const FString& Caption,int32 I)
    {
        if(!TSAVUnits::Feet())return Caption;
        if(IsDetail(I))return Caption.Replace(TEXT("(cm)"),TEXT("(in)"));
        if(I==RoundRadius)return Caption.Replace(TEXT("(m)"),TEXT("(ft)"));
        return Caption;
    }
    static FString FieldDisplay(const FString& Value,int32 I,bool Feet)
    {
        if(Feet&&(IsDetail(I)||I==RoundRadius)&&Value.IsNumeric())
            return TSAVUnits::Number(FCString::Atod(*Value)/Factor(I,true),8);
        return Value;
    }

	FString JoinFloatValues(const TArray<float>& Values)
	{
		TArray<FString> Parts;
		Parts.Reserve(Values.Num());
		for (const float Value : Values)
		{
			Parts.Add(FString::SanitizeFloat(Value, 2));
		}
		return FString::Join(Parts, TEXT(", "));
	}

	FString JoinEnabledIndices(const TArray<bool>& Values)
	{
		TArray<FString> Parts;
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			if (Values[Index])
			{
				Parts.Add(FString::FromInt(Index + 1));
			}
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
			if (Values.IsValidIndex(Index))
			{
				Values[Index] = true;
			}
		}
		return Values;
	}

	UTextBlock* CreateText(UWidgetTree& Tree, const FText& Text, const int32 FontSize, const FLinearColor& Color, const bool bWrap = false)
	{
		UTextBlock* TextBlock = Tree.ConstructWidget<UTextBlock>();
		TextBlock->SetText(Text);
		TextBlock->SetColorAndOpacity(Color);
		TextBlock->SetAutoWrapText(bWrap);
		FSlateFontInfo Font = TextBlock->GetFont();
		Font.Size = FontSize;
		TextBlock->SetFont(Font);
		return TextBlock;
	}

	UButton* CreateButton(UWidgetTree& Tree, const FText& Label, const FLinearColor& Color = RaisedColor)
	{
		UButton* Button = Tree.ConstructWidget<UButton>();
		Button->SetContent(CreateText(Tree, Label, 11, PrimaryTextColor));
		TSAVPanel::Button(*Button,Color==AccentColor?TSAVDialog::Action:Color,FMargin(5,6));
		return Button;
	}

	UEditableTextBox* CreateField(UWidgetTree& Tree, const FText& Hint, ETSAVNumber Kind=ETSAVNumber::Real)
	{
		UEditableTextBox* Field = Kind==ETSAVNumber::Text ? Tree.ConstructWidget<UEditableTextBox>() : Tree.ConstructWidget<UTSAVMathField>();
		if (auto* Numeric=Cast<UTSAVMathField>(Field)) Numeric->Kind=Kind;
		Field->SetHintText(Hint);
		TSAVPanel::Field(*Field,12);
		Field->SetSelectAllTextWhenFocused(true);
		Field->SetClearKeyboardFocusOnCommit(true);
		return Field;
	}

	void AddVertical(UVerticalBox& Parent, UWidget& Child, const FMargin& Padding = FMargin(0.0f), const bool bFill = false)
	{
		if (UVerticalBoxSlot* Slot = Parent.AddChildToVerticalBox(&Child))
		{
			Slot->SetPadding(Padding);
			Slot->SetHorizontalAlignment(HAlign_Fill);
			if (bFill)
			{
				Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			}
		}
	}

	UTextBlock* AddLabeledField(UWidgetTree& Tree, UVerticalBox& Parent, const FText& Label, UEditableTextBox& Field)
	{
		auto* Caption=CreateText(Tree, Label, 9, MutedTextColor);
		AddVertical(Parent, *Caption, FMargin(0.0f, 5.0f, 0.0f, 2.0f));
		AddVertical(Parent, Field);
		return Caption;
	}

	void AddSection(UWidgetTree& Tree, UVerticalBox& Parent, const FText& Number, const FText& Title, const FText& Help)
	{
		UBorder* Header = Tree.ConstructWidget<UBorder>();
		Header->SetBrushColor(RaisedColor);
		Header->SetPadding(FMargin(8.0f));
		UVerticalBox* Texts = Tree.ConstructWidget<UVerticalBox>();
		UTextBlock* TitleText = CreateText(Tree, FText::Format(NSLOCTEXT("TSAVPreVis", "LEDSectionTitle", "{0}  {1}"), Number, Title), 13, AccentColor);
		UTextBlock* HelpText = CreateText(Tree, Help, 9, MutedTextColor, true);
		AddVertical(*Texts, *TitleText);
		AddVertical(*Texts, *HelpText, FMargin(0.0f, 2.0f, 0.0f, 0.0f));
		Header->SetContent(Texts);
		AddVertical(Parent, *Header, FMargin(0.0f, 7.0f, 0.0f, 5.0f));
	}

	FText GetObjectDisplayName(const AActor* Actor)
	{
		if (const UTSAVSceneObjectComponent* SceneObject = Actor ? Actor->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr)
		{
			return SceneObject->DisplayName;
		}
		return FText::FromString(GetNameSafe(Actor));
	}

	const TCHAR* GetStyleAbbreviation(const ETSAVLEDPanelEdgeStyle Style)
	{
		switch (Style)
		{
		case ETSAVLEDPanelEdgeStyle::Square: return TEXT("SQ");
		case ETSAVLEDPanelEdgeStyle::DiagonalTopLeft: return TEXT("D-TL");
		case ETSAVLEDPanelEdgeStyle::DiagonalTopRight: return TEXT("D-TR");
		case ETSAVLEDPanelEdgeStyle::DiagonalBottomLeft: return TEXT("D-BL");
		case ETSAVLEDPanelEdgeStyle::DiagonalBottomRight: return TEXT("D-BR");
		case ETSAVLEDPanelEdgeStyle::RoundTopLeft: return TEXT("R-TL");
		case ETSAVLEDPanelEdgeStyle::RoundTopRight: return TEXT("R-TR");
		case ETSAVLEDPanelEdgeStyle::RoundBottomLeft: return TEXT("R-BL");
		case ETSAVLEDPanelEdgeStyle::RoundBottomRight: return TEXT("R-BR");
		case ETSAVLEDPanelEdgeStyle::Disabled: return TEXT("EMPTY");
		default: return TEXT("?");
		}
	}
}

TSharedRef<SWidget> UTSAVLEDWallConfiguratorWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	return Super::RebuildWidget();
}

void UTSAVLEDWallConfiguratorWidget::OpenForWall(ATSAVLEDWall* Wall)
{
	if (bBackdrop) return;
	ConfiguredWall = Wall;
	if (WidgetTree && WidgetTree->RootWidget)
	{
		RefreshAssetOptions();
		LoadFromWall();
	}
}

UTSAVLEDWallConfiguratorWidget* UTSAVLEDWallConfiguratorWidget::CreateBackdropEditor(
	APlayerController* Player, const FTSAVBackdropSpec& Draft, TFunction<void(const FTSAVBackdropSpec&)> OnAccepted)
{
	if (!IsValid(Player) || !Player->GetWorld() || !OnAccepted) return nullptr;
	auto* Editor = CreateWidget<UTSAVLEDWallConfiguratorWidget>(Player);
	if (!Editor) return nullptr;

	// A draft has no scene identity, command, media source or switcher binding.
	// Its cabinet fields follow exactly the same path as the post-build editor.
	FActorSpawnParameters Params;
	Params.ObjectFlags = RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.CustomPreSpawnInitialization = [](AActor* Actor)
	{
		Actor->SetActorHiddenInGame(true);
		Actor->SetActorEnableCollision(false);
	};
	auto* Scratch = Player->GetWorld()->SpawnActor<ATSAVBackdropWall>(ATSAVBackdropWall::StaticClass(), FTransform::Identity, Params);
	if (!Scratch) return nullptr;
	Draft.ApplyTo(*Scratch);
	Scratch->RebuildPanelLayout();
	Editor->ConfiguredWall = Scratch;
	Editor->bBackdrop = true;
	Editor->ReturnBackdrop = [Result = Draft, Accept = MoveTemp(OnAccepted)](const ATSAVLEDWall& Wall) mutable
	{
		Result.ReadFrom(Wall);
		Accept(Result);
	};
	Editor->SetIsFocusable(true);
	// The wizard is a viewport overlay at 200. Keep it alive, with its draft intact, underneath.
	Editor->AddToViewport(300);
	if (!Editor->IsInViewport())
	{
		Editor->ReleaseBackdrop();
		return nullptr;
	}
	Editor->SetUserFocus(Player);
	return Editor;
}

void UTSAVLEDWallConfiguratorWidget::OpenBackdrop(APlayerController* Player, const FTSAVBackdropSpec& Draft,
	TFunction<void(const FTSAVBackdropSpec&)> OnAccepted)
{
	auto* Editor=CreateBackdropEditor(Player, Draft, MoveTemp(OnAccepted));
	if (!Editor)
	{
		UE_LOG(LogTSAVPrevisRuntime, Warning, TEXT("Could not open the stage backdrop editor."));
		return;
	}
#if !UE_BUILD_SHIPPING
	if (FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVCabinetDragQA")))
	{
		TSAVDragReview::AfterLayout([Weak=TWeakObjectPtr<UTSAVLEDWallConfiguratorWidget>(Editor)]{
			auto* Widget=Weak.Get();
			if (!Widget || !Widget->PanelGrid || Widget->LayoutColumns<8 || Widget->LayoutRows<4) return;
			const auto& G=Widget->PanelGrid->GetCachedGeometry();
			const auto Cell=[&](int X,int Y)
			{
				return G.LocalToAbsolute(G.GetLocalSize()*FVector2D((X+.5)/Widget->LayoutColumns,(Y+.5)/Widget->LayoutRows));
			};
			const int X=Widget->LayoutColumns/2-1, Y=Widget->LayoutRows-1;
			const bool bRouted=TSAVDragReview::Drag(Widget->TakeWidget(),Cell(X,Y-3),Cell(X+1,Y));
			bool bExact=Widget->SelectionBeforeDrag.IsEmpty();
			for(int I=0;I<Widget->PanelSelection.Num();++I)
				bExact &= Widget->PanelSelection[I]==(I/Widget->LayoutColumns>=Y-3 &&
					FMath::IsWithinInclusive(I%Widget->LayoutColumns,X,X+1));
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CABINET_POINTER_%s routed=%d exact=%d"),bRouted && bExact?TEXT("PASS"):TEXT("FAIL"),bRouted,bExact);
			if (bExact)
			{
				Widget->BlankClicked();
				Widget->BeginPanelDrag({0,0},false,false);
				Widget->UpdatePanelDrag({1,Y});
				Widget->FinishPanelDrag(false);
			}
		});
	}
#endif
}

void UTSAVLEDWallConfiguratorWidget::ReleaseBackdrop()
{
	if (!bBackdrop) return;
	ReturnBackdrop = nullptr;
	if (IsValid(ConfiguredWall)) ConfiguredWall->Destroy();
	ConfiguredWall = nullptr;
}

void UTSAVLEDWallConfiguratorWidget::NativeDestruct()
{
	ReleaseBackdrop();
	Super::NativeDestruct();
}

FReply UTSAVLEDWallConfiguratorWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	if (!SelectionBeforeDrag.IsEmpty() && KeyEvent.GetKey() == EKeys::Escape)
	{
		FinishPanelDrag(true);
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (bBackdrop && KeyEvent.GetKey() == EKeys::Escape)
	{
		CloseConfigurator();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, KeyEvent);
}

FIntPoint UTSAVLEDWallConfiguratorWidget::PanelAt(const FVector2D& ScreenPosition, bool bClamp) const
{
	if (!PanelGrid || !CenterScroll || !PanelCellCount) return FIntPoint::NoneValue;
	// Use the grid's transform, including DPI, scale-to-fit and scroll offset.
	const FGeometry& Grid = PanelGrid->GetCachedGeometry();
	const FVector2D Size = Grid.GetLocalSize();
	if (Size.X <= 0 || Size.Y <= 0 || (!bClamp &&
		(!Grid.IsUnderLocation(ScreenPosition) || !CenterScroll->GetCachedGeometry().IsUnderLocation(ScreenPosition))))
		return FIntPoint::NoneValue;
	const FVector2D Local = Grid.AbsoluteToLocal(ScreenPosition);
	return FIntPoint(FMath::Clamp(FMath::FloorToInt(Local.X * LayoutColumns / Size.X), 0, LayoutColumns - 1),
		FMath::Clamp(FMath::FloorToInt(Local.Y * LayoutRows / Size.Y), 0, LayoutRows - 1));
}

FReply UTSAVLEDWallConfiguratorWidget::NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const FIntPoint Start = PanelAt(Event.GetScreenSpacePosition(), false);
		if (Start != FIntPoint::NoneValue)
		{
			if (!CommitPanelFields()) return FReply::Handled();
			BeginPanelDrag(Start, Event.IsShiftDown(), Event.IsControlDown());
			const TSharedRef<SWidget> Editor = TakeWidget();
			return FReply::Handled().CaptureMouse(Editor).SetUserFocus(Editor, EFocusCause::Mouse);
		}
	}
	return Super::NativeOnPreviewMouseButtonDown(Geometry, Event);
}

FReply UTSAVLEDWallConfiguratorWidget::NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (SelectionBeforeDrag.IsEmpty()) return Super::NativeOnMouseMove(Geometry, Event);
	UpdatePanelDrag(PanelAt(Event.GetScreenSpacePosition(), true));
	return FReply::Handled();
}

FReply UTSAVLEDWallConfiguratorWidget::NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton || (SelectionBeforeDrag.IsEmpty() && !HasMouseCapture()))
		return Super::NativeOnMouseButtonUp(Geometry, Event);
	UpdatePanelDrag(PanelAt(Event.GetScreenSpacePosition(), true));
	FinishPanelDrag(false);
	return FReply::Handled().ReleaseMouseCapture();
}

void UTSAVLEDWallConfiguratorWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& Event)
{
	FinishPanelDrag(true);
	Super::NativeOnMouseCaptureLost(Event);
}

void UTSAVLEDWallConfiguratorWidget::BeginPanelDrag(FIntPoint Start, bool bExtend, bool bToggle)
{
	SelectionBeforeDrag = PanelSelection;
	bExtendDrag = bExtend;
	bToggleDrag = bToggle;
	DragOrigin = bExtend && SelectionAnchor != FIntPoint::NoneValue ? SelectionAnchor : Start;
	DragEnd = FIntPoint::NoneValue;
	UpdatePanelDrag(Start);
}

void UTSAVLEDWallConfiguratorWidget::UpdatePanelDrag(FIntPoint End)
{
	if (End == DragEnd || End == FIntPoint::NoneValue || SelectionBeforeDrag.Num() != PanelCellCount) return;
	DragEnd = End;
	const FIntPoint Min = DragOrigin.ComponentMin(End);
	const FIntPoint Max = DragOrigin.ComponentMax(End);
	// Always start from the snapshot so shrinking a rectangle and crossing back
	// over previously toggled cells both give the original selection back.
	for (int32 Index = 0; Index < PanelCellCount; ++Index)
	{
		const bool bInside = FMath::IsWithinInclusive(Index % LayoutColumns, Min.X, Max.X)
			&& FMath::IsWithinInclusive(Index / LayoutColumns, Min.Y, Max.Y);
		const bool bPrevious = SelectionBeforeDrag[Index];
		const bool bSelected = bToggleDrag ? bPrevious != bInside : bInside || (bExtendDrag && bPrevious);
		if (PanelSelection[Index] == bSelected) continue;
		PanelSelection[Index] = bSelected;
		auto* Cell = CastChecked<UTSAVLEDPanelCellButton>(PanelGrid->GetChildAt(Index));
		Cell->SetBackgroundColor(bSelected ? TSAVLEDConfigurator::Private::SelectedColor : CellColors[Index]);
	}
	RefreshSelectionCount();
}

void UTSAVLEDWallConfiguratorWidget::FinishPanelDrag(bool bCancel)
{
	if (SelectionBeforeDrag.IsEmpty()) return;
	if (bCancel)
	{
		PanelSelection = MoveTemp(SelectionBeforeDrag);
		RebuildPanelGrid();
	}
	else
	{
		SelectionAnchor = DragOrigin;
		SelectionBeforeDrag.Reset();
	}
	RefreshPanelFields();
	RefreshCurvePreview();
}

void UTSAVLEDWallConfiguratorWidget::CloseConfigurator()
{
	ReleaseBackdrop();
	RemoveFromParent();
}

void UTSAVLEDWallConfiguratorWidget::BuildLayout()
{
	using namespace TSAVLEDConfigurator::Private;
	SetIsFocusable(true);
    TSAVUnits::OnChanged().RemoveAll(this);
    TSAVUnits::OnChanged().AddUObject(this,&UTSAVLEDWallConfiguratorWidget::UnitsChanged);
    bFeetFields=TSAVUnits::Feet();
    UnitCaptions.Reset();
    UnitBaseLabels.Reset();
    Hints.Reset();
	Fields.Reset();

	UBorder* Root = WidgetTree->ConstructWidget<UBorder>();
	Root->SetBrushColor(BackgroundColor);
	Root->SetPadding(FMargin(16.0f));
	WidgetTree->RootWidget = Root;

	UVerticalBox* Page = WidgetTree->ConstructWidget<UVerticalBox>();
	Root->SetContent(Page);

	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
	UVerticalBox* Titles = WidgetTree->ConstructWidget<UVerticalBox>();
	AddVertical(*Titles, *CreateText(*WidgetTree, bBackdrop ? FText::FromString(TEXT("STAGE LED BACKDROP")) :
		NSLOCTEXT("TSAVPreVis", "RuntimeLEDBuilderTitle", "LED WALL CONFIGURATOR"), 24, AccentColor));
	AddVertical(*Titles, *CreateText(*WidgetTree, bBackdrop ? FText::FromString(TEXT("Design the center screen. Set its height, setback and switcher output in event setup.")) :
		NSLOCTEXT("TSAVPreVis", "RuntimeLEDBuilderSubtitle", "Choose a size, check the grid, then create or update your wall."), 10, MutedTextColor, true));
	if (UHorizontalBoxSlot* LayoutSlot = Header->AddChildToHorizontalBox(Titles))
	{
		LayoutSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LayoutSlot->SetVerticalAlignment(VAlign_Center);
	}
	EditingWallText = CreateText(*WidgetTree, FText::GetEmpty(), 11, PrimaryTextColor, true);
	EditingWallText->SetWrapTextAt(240.f);
	if (UHorizontalBoxSlot* LayoutSlot = Header->AddChildToHorizontalBox(EditingWallText))
	{
		LayoutSlot->SetPadding(FMargin(10.0f, 0.0f));
		LayoutSlot->SetVerticalAlignment(VAlign_Center);
	}
	UndoButton = CreateButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDBuilderUndo", "UNDO EDIT"));
	UndoButton->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::UndoClicked);
	RedoButton = CreateButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDBuilderRedo", "REDO EDIT"));
	RedoButton->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::RedoClicked);
	UButton* CloseButton = CreateButton(*WidgetTree, bBackdrop ? FText::FromString(TEXT("CANCEL")) :
		NSLOCTEXT("TSAVPreVis", "LEDBuilderClose", "BACK TO EVENT"), FLinearColor(0.42f, 0.08f, 0.09f, 1.0f));
	CloseButton->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::CloseClicked);
	for (UButton* Button : { UndoButton.Get(), RedoButton.Get(), CloseButton })
	{
		if (bBackdrop && Button != CloseButton) continue;
		if (UHorizontalBoxSlot* LayoutSlot = Header->AddChildToHorizontalBox(Button))
		{
			LayoutSlot->SetPadding(FMargin(3.0f));
			LayoutSlot->SetVerticalAlignment(VAlign_Center);
		}
	}
	AddVertical(*Page, *Header, FMargin(0.0f, 0.0f, 0.0f, 10.0f));

	UndoButton->SetToolTipText(FText::FromString(TEXT("Undo the last event edit. This reloads the draft.")));
	RedoButton->SetToolTipText(FText::FromString(TEXT("Redo the last event edit. This reloads the draft.")));
	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>();
	AddVertical(*Page, *Body, FMargin(0.0f), true);

	auto MakeColumn = [this, Body](const float Weight) -> UVerticalBox*
	{
		using namespace TSAVLEDConfigurator::Private;
		UBorder* Border = WidgetTree->ConstructWidget<UBorder>();
		Border->SetBrushColor(PanelColor);
		Border->SetPadding(FMargin(10.0f));
		UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
		TSAVPanel::Scroll(*Scroll);
		UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>();
		Scroll->AddChild(Content);
		Border->SetContent(Scroll);
		if (UHorizontalBoxSlot* Slot = Body->AddChildToHorizontalBox(Border))
		{
			FSlateChildSize ColumnSize(ESlateSizeRule::Fill);
			ColumnSize.Value = Weight;
			Slot->SetSize(ColumnSize);
			Slot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
			Slot->SetVerticalAlignment(VAlign_Fill);
		}
		return Content;
	};

	UVerticalBox* Left = MakeColumn(0.66f);

	auto AddField = [this](UVerticalBox& Parent, const FText& Label, const FText& Hint) -> UEditableTextBox*
	{
		const int32 I=Fields.Num();
        UnitBaseLabels.Add(Label.ToString());
        Hints.Add(Hint.ToString());
        const auto Kind = I==WallName ? ETSAVNumber::Text :
			I==CurvedColumns || I==FlatRows ? ETSAVNumber::Indices :
			I>=ColumnSeams && I<=FlatRows ? ETSAVNumber::List :
			I==Columns || I==Rows || I==PanelResolutionX || I==PanelResolutionY || I==CircuitCountLimit ||
			(I>=CanvasWidth && I<=CanvasY) ? ETSAVNumber::Whole : ETSAVNumber::Real;
        UEditableTextBox* Field = TSAVLEDConfigurator::Private::CreateField(*WidgetTree, FText::FromString(FieldDisplay(Hints.Last(),I,bFeetFields)), Kind);
		Fields.Add(Field);
		Field->OnTextCommitted.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::FieldCommitted);
		UnitCaptions.Add(TSAVLEDConfigurator::Private::AddLabeledField(*WidgetTree, Parent, FText::FromString(UnitsLabel(UnitBaseLabels.Last(),I)), *Field));
		return Field;
	};

	AddVertical(*Left, *CreateText(*WidgetTree, FText::FromString(TEXT("QUICK SIZES")), 13, AccentColor));
	AddVertical(*Left, *CreateText(*WidgetTree, FText::FromString(TEXT("Select a grid in cabinets. Sizes use your chosen cabinet and preserve overlapping shapes.")), 10, MutedTextColor, true), FMargin(0,4));
	UButton* Wide = CreateButton(*WidgetTree, FText::FromString(TEXT("16 x 9     Presentation")));
	UButton* Standard = CreateButton(*WidgetTree, FText::FromString(TEXT("8 x 4       Stage screen")));
	UButton* Banner = CreateButton(*WidgetTree, FText::FromString(TEXT("12 x 3     Banner")));
	Wide->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::WideClicked);
	Standard->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::StandardClicked);
	Banner->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::BannerClicked);
	for (UButton* Preset : { Wide, Standard, Banner }) AddVertical(*Left, *Preset, FMargin(0,2));

	AddSection(*WidgetTree, *Left, FText::FromString(TEXT("1")), NSLOCTEXT("TSAVPreVis", "LEDCabinetSection", "CABINET"),
		NSLOCTEXT("TSAVPreVis", "LEDCabinetHelp", "Choose a cabinet, or select Custom cabinet to edit its dimensions and pixel count."));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDWallName", "Wall name"), NSLOCTEXT("TSAVPreVis", "LEDWallNameHint", "LED Wall"));
	if (bBackdrop)
	{
		Fields[WallName]->SetVisibility(ESlateVisibility::Collapsed);
		UnitCaptions[WallName]->SetVisibility(ESlateVisibility::Collapsed);
	}
	PanelPresetCombo = WidgetTree->ConstructWidget<UComboBoxString>();
	TSAVPanel::Combo(*PanelPresetCombo);
	PanelPresetCombo->OnSelectionChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::PanelPresetChanged);
	AddVertical(*Left, *CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDPreset", "Cabinet definition"), 9, MutedTextColor), FMargin(0.0f, 5.0f, 0.0f, 2.0f));
	AddVertical(*Left, *PanelPresetCombo);
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDPanelWidth", "Width (cm)"), FText::FromString(TEXT("50")));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDPanelHeight", "Height (cm)"), FText::FromString(TEXT("50")));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDPanelDepth", "Depth (cm)"), FText::FromString(TEXT("12")));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDPanelPixelsX", "Pixels X"), FText::FromString(TEXT("128")));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDPanelPixelsY", "Pixels Y"), FText::FromString(TEXT("128")));

	AddSection(*WidgetTree, *Left, FText::FromString(TEXT("2")), NSLOCTEXT("TSAVPreVis", "LEDWallSection", "WALL"),
		NSLOCTEXT("TSAVPreVis", "LEDWallHelp", "Set how many cabinets run across and down. The grid updates when you finish each entry."));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDColumns", "Columns (1-64)"), FText::FromString(TEXT("8")));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDRows", "Rows (1-64)"), FText::FromString(TEXT("4")));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDPanelGap", "Rear cabinet gap (cm)"), FText::FromString(TEXT("0.5")));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDBorder", "Outer border (cm)"), FText::FromString(TEXT("2")));
	AddField(*Left, NSLOCTEXT("TSAVPreVis", "LEDRoundRadius", "Rounded edge radius (m)"), FText::FromString(TEXT("0.5")));

	AddSection(*WidgetTree, *Left, FText::FromString(TEXT("2B")), FText::FromString(TEXT("POWER")),
		FText::FromString(TEXT("Use each cabinet's maximum input. Circuits follow the link order and skip empty positions. Check branch limits in Show Planner.")));
	AddField(*Left, FText::FromString(TEXT("Max watts per cabinet")), FText::FromString(TEXT("200")));
	AddField(*Left, FText::FromString(TEXT("Power factor (0.01 to 1)")), FText::FromString(TEXT("0.95")));
	AddField(*Left, FText::FromString(TEXT("Circuit voltage (V)")), FText::FromString(TEXT("120")));
	AddField(*Left, FText::FromString(TEXT("Max cabinets per circuit")), FText::FromString(TEXT("8")));
	ConfirmPowerCheck = WidgetTree->ConstructWidget<UCheckBox>();
	ConfirmPowerCheck->SetContent(CreateText(*WidgetTree, FText::FromString(TEXT("I checked the cabinet ratings")), 10, PrimaryTextColor, true));
	ConfirmPowerCheck->OnCheckStateChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::MappingChanged);
	AddVertical(*Left, *ConfirmPowerCheck, FMargin(0,6,0,2));
	for (const int32 I : {CabinetWatts, PowerFactor, SupplyVolts, CircuitCountLimit})
		Fields[I]->OnTextChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::PowerEdited);
	PowerSummaryText = CreateText(*WidgetTree, FText::GetEmpty(), 10, PrimaryTextColor, true);
	AddVertical(*Left, *PowerSummaryText, FMargin(0,5,0,4));
	LinkPatternCombo = WidgetTree->ConstructWidget<UComboBoxString>();
	TSAVPanel::Combo(*LinkPatternCombo);
	LinkPatternCombo->AddOption(TEXT("Rows: Left to Right"));
	LinkPatternCombo->AddOption(TEXT("Rows: Serpentine"));
	LinkPatternCombo->SetSelectedIndex(1);
	LinkPatternCombo->OnSelectionChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::LinkChanged);
	AddVertical(*Left, *CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDLinkPattern", "Automatic cabinet order"), 9, MutedTextColor), FMargin(0.0f, 5.0f, 0.0f, 2.0f));
	AddVertical(*Left, *LinkPatternCombo);
	ShowSeamsCheck = WidgetTree->ConstructWidget<UCheckBox>();
	ShowSeamsCheck->SetIsChecked(true);
	ShowSeamsCheck->SetContent(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDShowSeams", "Show cabinet seams"), 10, PrimaryTextColor));
	AddVertical(*Left, *ShowSeamsCheck, FMargin(0.0f, 8.0f, 0.0f, 2.0f));
	UButton* RefreshLayout = CreateButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDRefreshLayout", "REFRESH LAYOUT PREVIEW"), AccentColor);
	RefreshLayout->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::RefreshPreviewClicked);
	AddVertical(*Left, *RefreshLayout, FMargin(0.0f, 8.0f, 0.0f, 0.0f));

	// Center column: the visual cabinet layout and processor-canvas preview.
	UBorder* CenterBorder = WidgetTree->ConstructWidget<UBorder>();
	CenterBorder->SetBrushColor(PanelColor);
	CenterBorder->SetPadding(FMargin(10.0f));
	if (UHorizontalBoxSlot* LayoutSlot = Body->AddChildToHorizontalBox(CenterBorder))
	{
		LayoutSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LayoutSlot->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
		LayoutSlot->SetVerticalAlignment(VAlign_Fill);
	}
	UVerticalBox* Center = WidgetTree->ConstructWidget<UVerticalBox>();
	CenterScroll = WidgetTree->ConstructWidget<UScrollBox>();
	TSAVPanel::Scroll(*CenterScroll);
	CenterScroll->AddChild(Center);
	CenterBorder->SetContent(CenterScroll);
	AddSection(*WidgetTree, *Center, FText::FromString(TEXT("3")), NSLOCTEXT("TSAVPreVis", "LEDLayoutSection", "CABINET SHAPE GRID"),
		NSLOCTEXT("TSAVPreVis", "LEDLayoutHelp", "Click or drag to select. Shift extends from the last click. Ctrl toggles a rectangle. Blank creates an opening and skips the signal chain."));
	UHorizontalBox* ShapeTools = WidgetTree->ConstructWidget<UHorizontalBox>();
	PanelStyleCombo = WidgetTree->ConstructWidget<UComboBoxString>();
	TSAVPanel::Combo(*PanelStyleCombo);
	for (const TCHAR* Option : { TEXT("Square"), TEXT("Diagonal: Top Left"), TEXT("Diagonal: Top Right"), TEXT("Diagonal: Bottom Left"), TEXT("Diagonal: Bottom Right"), TEXT("Round: Top Left"), TEXT("Round: Top Right"), TEXT("Round: Bottom Left"), TEXT("Round: Bottom Right"), TEXT("Disabled / Empty") })
	{
		PanelStyleCombo->AddOption(Option);
	}
	PanelStyleCombo->SetSelectedIndex(0);
	PanelStyleCombo->OnSelectionChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::PanelStyleChanged);
	if (UHorizontalBoxSlot* LayoutSlot = ShapeTools->AddChildToHorizontalBox(PanelStyleCombo))
	{
		LayoutSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LayoutSlot->SetPadding(FMargin(0.0f, 0.0f, 5.0f, 0.0f));
	}
	UButton* ApplyStyle = CreateButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDApplyStyle", "APPLY SHAPE"), AccentColor);
	ApplyStyle->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::ApplyStyleClicked);
	ShapeTools->AddChildToHorizontalBox(ApplyStyle);
	AddVertical(*Center, *ShapeTools);
	CircuitViewCheck = WidgetTree->ConstructWidget<UCheckBox>();
	CircuitViewCheck->SetContent(CreateText(*WidgetTree, FText::FromString(TEXT("Show power circuits on grid")), 10, PrimaryTextColor));
	CircuitViewCheck->OnCheckStateChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::CircuitViewChanged);
	AddVertical(*Center, *CircuitViewCheck, FMargin(0,4,0,0));
	UHorizontalBox* SelectionTools = WidgetTree->ConstructWidget<UHorizontalBox>();
	UButton* SelectAll = CreateButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDSelectAll", "ALL"));
	SelectAll->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::SelectAllClicked);
	UButton* ClearSelection = CreateButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDClearSelection", "CLEAR"));
	ClearSelection->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::ClearSelectionClicked);
	UButton* ResetShape = CreateButton(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDResetShape", "SQUARE"));
	ResetShape->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::ResetStyleClicked);
	auto* Blank = CreateButton(*WidgetTree, FText::FromString(TEXT("BLANK")));
	Blank->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::BlankClicked);
	auto* Restore = CreateButton(*WidgetTree, FText::FromString(TEXT("RESTORE")));
	Restore->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::RestoreClicked);
	Restore->SetToolTipText(FText::FromString(TEXT("Fill selected openings. Reuse the previous shape if blanked in this draft.")));
	for (UButton* Button : { SelectAll, ClearSelection, Blank, Restore, ResetShape })
	{
		if (UHorizontalBoxSlot* LayoutSlot = SelectionTools->AddChildToHorizontalBox(Button))
		{
			LayoutSlot->SetPadding(FMargin(0.0f, 5.0f, 5.0f, 0.0f));
		}
	}
	SelectionStatusText = CreateText(*WidgetTree, FText::GetEmpty(), 9, MutedTextColor);
	if (UHorizontalBoxSlot* LayoutSlot = SelectionTools->AddChildToHorizontalBox(SelectionStatusText))
	{
		LayoutSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LayoutSlot->SetVerticalAlignment(VAlign_Center);
	}
	SelectionStatusText->SetAutoWrapText(true);
	AddVertical(*Center, *SelectionTools);

	UScaleBox* GridScale = WidgetTree->ConstructWidget<UScaleBox>();
	GridScale->SetStretch(EStretch::ScaleToFit);
	GridScale->SetStretchDirection(EStretchDirection::DownOnly);
	PanelGrid = WidgetTree->ConstructWidget<UUniformGridPanel>();
	PanelGrid->SetMinDesiredSlotWidth(42.0f);
	PanelGrid->SetMinDesiredSlotHeight(34.0f);
	GridScale->SetContent(PanelGrid);
	USizeBox* GridHeight = WidgetTree->ConstructWidget<USizeBox>();
	GridHeight->SetHeightOverride(265.0f);
	GridHeight->SetContent(GridScale);
	AddVertical(*Center, *GridHeight, FMargin(0.0f, 5.0f));

	AddVertical(*Center, *CreateText(*WidgetTree, FText::FromString(TEXT("SELECTED CABINETS    |    * custom angle")), 11, AccentColor));
	AddVertical(*Center, *CreateText(*WidgetTree, FText::FromString(TEXT("Turn and tilt offset the wall angle. Total curve bends both halves. Use half-degree steps. Leave mixed fields blank to keep individual values.")), 9, MutedTextColor, true));
	PanelAngleTools = WidgetTree->ConstructWidget<UVerticalBox>();
	PanelFields.Reset();
	auto* Angles = WidgetTree->ConstructWidget<UHorizontalBox>();
	for (const TCHAR* Label : BendLabels)
	{
		auto* Box = WidgetTree->ConstructWidget<UVerticalBox>();
		auto* Field = CreateField(*WidgetTree, FText::GetEmpty(), ETSAVNumber::Text);
		Field->SetToolTipText(TSAVCalc::Hint());
		Field->OnTextCommitted.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::PanelAnglesCommitted);
		const int32 Index = PanelFields.Add(Field);
		if (Index == PanelCurveA || Index == PanelCurveB) Box->SetVisibility(ESlateVisibility::Collapsed);
		if (Index == PanelCurveTotal)
			Field->SetToolTipText(FText::FromString(TEXT("Splits the angle between the two halves in 0.5 degree steps. For example, 5.5 gives 3 and 2.5.")));
		AddLabeledField(*WidgetTree, *Box, FText::FromString(Label), *Field);
		auto* AngleSlot = Angles->AddChildToHorizontalBox(Box);
		AngleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		AngleSlot->SetPadding(FMargin(0, 0, 4, 4));
	}
	AddVertical(*PanelAngleTools, *Angles);
	auto* AngleActions = WidgetTree->ConstructWidget<UHorizontalBox>();
	SplitCurveCheck = WidgetTree->ConstructWidget<UCheckBox>();
	SplitCurveCheck->SetContent(CreateText(*WidgetTree, FText::FromString(TEXT("Edit halves A / B")), 10, PrimaryTextColor));
	SplitCurveCheck->SetToolTipText(FText::FromString(TEXT("Set the bend of each half separately. Opposite signs create an S-curve.")));
	SplitCurveCheck->OnCheckStateChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::SplitCurveChanged);
	AngleActions->AddChildToHorizontalBox(SplitCurveCheck)->SetPadding(FMargin(0, 0, 12, 6));
	auto* ApplyAngles = CreateButton(*WidgetTree, FText::FromString(TEXT("Apply to selection")), AccentColor);
	ApplyAngles->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::ApplyPanelAnglesClicked);
	auto* Inherit = CreateButton(*WidgetTree, FText::FromString(TEXT("Use wall angles")));
	Inherit->SetToolTipText(FText::FromString(TEXT("Remove custom angles from the selection. Follow the wall's seam and curve settings again.")));
	Inherit->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::ResetPanelAnglesClicked);
	for (auto* Button : { ApplyAngles, Inherit })
		AngleActions->AddChildToHorizontalBox(Button)->SetPadding(FMargin(0, 0, 4, 6));
	AddVertical(*PanelAngleTools, *AngleActions);
	AddVertical(*Center, *PanelAngleTools);

	SummaryText = CreateText(*WidgetTree, FText::GetEmpty(), 10, PrimaryTextColor, true);
	AddVertical(*Center, *SummaryText, FMargin(0.0f, 2.0f, 0.0f, 7.0f));
	AddSection(*WidgetTree, *Center, FText::FromString(TEXT("3B")), FText::FromString(TEXT("WALL SUPPORT")),
		FText::FromString(TEXT("Choose the wall support. Verify attachments, sling lengths and loads with your rigger.")));
	SupportCombo = WidgetTree->ConstructWidget<UComboBoxString>();
	TSAVPanel::Combo(*SupportCombo);
	SupportCombo->OnSelectionChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::LinkChanged);
	AddVertical(*Center, *SupportCombo);
	SupportSummaryText = CreateText(*WidgetTree, FText::GetEmpty(), 10, PrimaryTextColor, true);
	AddVertical(*Center, *SupportSummaryText, FMargin(0,4,0,3));
	HeaderControls=WidgetTree->ConstructWidget<UNativeWidgetHost>();
	HeaderControls->SetVisibility(ESlateVisibility::Collapsed);
	AddVertical(*Center, *HeaderControls);

	AddSection(*WidgetTree, *Center, FText::FromString(TEXT("4")), NSLOCTEXT("TSAVPreVis", "LEDCanvasSection", "PROCESSOR CANVAS"),
		NSLOCTEXT("TSAVPreVis", "LEDCanvasHelp", "Move cabinets together on the input. Choose Port mapping to drag a cable path."));
	UButton* EditMap = CreateButton(*WidgetTree,FText::FromString(TEXT("Pixel map + ports")));
	EditMap->OnClicked.AddDynamic(this,&UTSAVLEDWallConfiguratorWidget::OpenPixelMap);
	AddVertical(*Center,*EditMap,FMargin(0,5));
	MappingCheck = WidgetTree->ConstructWidget<UCheckBox>();
	MappingCheck->SetContent(CreateText(*WidgetTree, FText::FromString(TEXT("Use pixel map   /   Off stretches the full input")), 10, PrimaryTextColor, true));
	MappingCheck->OnCheckStateChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::MappingChanged);
	AddVertical(*Center, *MappingCheck, FMargin(0,4));
	CanvasPreview = WidgetTree->ConstructWidget<UNativeWidgetHost>();
	USizeBox* CanvasHeightBox = WidgetTree->ConstructWidget<USizeBox>();
	CanvasHeightBox->SetHeightOverride(135.0f);
	CanvasHeightBox->SetContent(CanvasPreview);
	AddVertical(*Center, *CanvasHeightBox);
	CanvasStatusText = CreateText(*WidgetTree, FText::GetEmpty(), 10, SuccessColor, true);
	AddVertical(*Center, *CanvasStatusText, FMargin(0.0f, 5.0f, 0.0f, 0.0f));

	UButton* FitCanvas = CreateButton(*WidgetTree, FText::FromString(TEXT("Reset map to wall pixels")));
	FitCanvas->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::FitCanvasClicked);
	AddVertical(*Center, *FitCanvas, FMargin(0,5));

	UVerticalBox* Right = MakeColumn(0.76f);
	AddSection(*WidgetTree, *Right, FText::FromString(TEXT("5")), NSLOCTEXT("TSAVPreVis", "LEDCurvesSection", "CURVES & OVERRIDES"),
		NSLOCTEXT("TSAVPreVis", "LEDCurvesHelp", "Set wall angles in half-degree steps. Cabinets marked * keep their own angles until you select them and choose Use wall angles. The diagrams follow your selection."));
	CurvePreview = WidgetTree->ConstructWidget<UNativeWidgetHost>();
	CurvePreview->SetContent(SNew(SBendPreview));
	AddVertical(*Right, *CurvePreview);
	UHorizontalBox* Views = WidgetTree->ConstructWidget<UHorizontalBox>();
	PlanCaption = CreateText(*WidgetTree, FText::GetEmpty(), 9, AccentColor);
	ProfileCaption = CreateText(*WidgetTree, FText::GetEmpty(), 9, FLinearColor(1.f,.57f,.14f));
	Views->AddChildToHorizontalBox(PlanCaption)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Views->AddChildToHorizontalBox(ProfileCaption);
	AddVertical(*Right,*Views,FMargin(0,0,0,6));
	UniformAngle = CreateField(*WidgetTree,FText::FromString(TEXT("Degrees")));
	UniformAngle->SetText(FText::FromString(TEXT("5")));
	UButton* Across = CreateButton(*WidgetTree,FText::FromString(TEXT("Columns")));
	UButton* Down = CreateButton(*WidgetTree,FText::FromString(TEXT("Rows")));
	UButton* Smooth = CreateButton(*WidgetTree,FText::FromString(TEXT("Curved panels")));
	UButton* Flat = CreateButton(*WidgetTree,FText::FromString(TEXT("Flatten")));
	Across->OnClicked.AddDynamic(this,&UTSAVLEDWallConfiguratorWidget::BendColumnsClicked);
	Down->OnClicked.AddDynamic(this,&UTSAVLEDWallConfiguratorWidget::BendRowsClicked);
	Smooth->OnClicked.AddDynamic(this,&UTSAVLEDWallConfiguratorWidget::BendPanelsClicked);
	Flat->OnClicked.AddDynamic(this,&UTSAVLEDWallConfiguratorWidget::FlattenClicked);
	Across->SetToolTipText(FText::FromString(TEXT("Set all vertical seams and remove internal curves.")));
	Down->SetToolTipText(FText::FromString(TEXT("Set all horizontal seams. The top row stays vertical.")));
	Smooth->SetToolTipText(FText::FromString(TEXT("Split the angle across both halves of every panel. Clear column seams and flat rows.")));
	Flat->SetToolTipText(FText::FromString(TEXT("Clear shared seams, curves and row overrides. Keep individual cabinet edits.")));
	UHorizontalBox* Bends = WidgetTree->ConstructWidget<UHorizontalBox>();
	for (UWidget* Child : TArray<UWidget*>{UniformAngle.Get(), Across, Down, Smooth, Flat})
	{
		auto* BendSlot = Bends->AddChildToHorizontalBox(Child);
		if (Child == UniformAngle.Get()) BendSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		BendSlot->SetPadding(FMargin(0,0,3,0));
	}
	AddVertical(*Right,*Bends,FMargin(0,0,0,4));
	AddVertical(*Right,*CreateText(*WidgetTree,FText::FromString(TEXT("Separate angles with commas. Rows and columns start at 1.")),9,MutedTextColor,true));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDColumnSeams", "Column seam angles (C-1)"), FText::FromString(TEXT("0, 0, 0")));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDRowSeams", "Row seam angles (R-1)"), FText::FromString(TEXT("0, 0")));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDCurvedColumns", "Internally curved columns"), FText::FromString(TEXT("3, 4")));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDCurveA", "Internal half A angles (C)"), FText::FromString(TEXT("0, 0, 30, 30")));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDCurveB", "Internal half B angles (C)"), FText::FromString(TEXT("0, 0, 30, 30")));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDFlatRows", "Flat row overrides"), FText::FromString(TEXT("1")));

	AddSection(*WidgetTree, *Right, FText::FromString(TEXT("6")), NSLOCTEXT("TSAVPreVis", "LEDCanvasInputsSection", "CANVAS & LOOK"),
		NSLOCTEXT("TSAVPreVis", "LEDCanvasInputsHelp", "Set the top-left processor pixel, output canvas, brightness, and physical subpixel simulation."));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDCanvasWidth", "Canvas width"), FText::FromString(TEXT("4096")));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDCanvasHeight", "Canvas height"), FText::FromString(TEXT("2160")));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDCanvasX", "Screen X"), FText::FromString(TEXT("0")));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDCanvasY", "Screen Y"), FText::FromString(TEXT("0")));
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDEmissive", "Emissive strength"), FText::FromString(TEXT("3")));
	SubpixelCombo = WidgetTree->ConstructWidget<UComboBoxString>();
	TSAVPanel::Combo(*SubpixelCombo);
	SubpixelCombo->AddOption(TEXT("Off (Solid Video)"));
	SubpixelCombo->AddOption(TEXT("Rectangle RGB"));
	SubpixelCombo->AddOption(TEXT("Round RGB"));
	SubpixelCombo->AddOption(TEXT("Round Linear"));
	SubpixelCombo->SetSelectedIndex(0);
	AddVertical(*Right, *CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDSubpixel", "Subpixel layout"), 9, MutedTextColor), FMargin(0.0f, 5.0f, 0.0f, 2.0f));
	AddVertical(*Right, *SubpixelCombo);
	AddField(*Right, NSLOCTEXT("TSAVPreVis", "LEDSubpixelStrength", "Subpixel strength (0-1)"), FText::FromString(TEXT("1")));

	// Routing is selected in the wizard, before there is a live switcher.
	if (!bBackdrop)
	{
		AddSection(*WidgetTree, *Right, FText::FromString(TEXT("7")), NSLOCTEXT("TSAVPreVis", "LEDVideoSection", "VIDEO ROUTING"),
			NSLOCTEXT("TSAVPreVis", "LEDVideoHelp", "Select a switcher and output, or choose Direct to use an available video source."));
		SwitcherCombo = WidgetTree->ConstructWidget<UComboBoxString>();
		TSAVPanel::Combo(*SwitcherCombo);
		VideoBusCombo = WidgetTree->ConstructWidget<UComboBoxString>();
		TSAVPanel::Combo(*VideoBusCombo);
		for (const TCHAR* Bus : { TEXT("Program"), TEXT("Preview"), TEXT("Aux 1"), TEXT("Aux 2") })
		{
			VideoBusCombo->AddOption(Bus);
		}
		VideoBusCombo->SetSelectedIndex(0);
		MediaSourceCombo = WidgetTree->ConstructWidget<UComboBoxString>();
		TSAVPanel::Combo(*MediaSourceCombo);
		SwitcherCombo->OnSelectionChanged.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::RouteChanged);
		AddVertical(*Right, *CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDSwitcher", "Video switcher"), 9, MutedTextColor), FMargin(0.0f, 5.0f, 0.0f, 2.0f));
		AddVertical(*Right, *SwitcherCombo);
		AddVertical(*Right, *CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDBus", "Switcher bus"), 9, MutedTextColor), FMargin(0.0f, 5.0f, 0.0f, 2.0f));
		AddVertical(*Right, *VideoBusCombo);
		AddVertical(*Right, *CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDDirectSource", "Direct Media / NDI Source"), 9, MutedTextColor), FMargin(0.0f, 5.0f, 0.0f, 2.0f));
		AddVertical(*Right, *MediaSourceCombo);
		AutoPlayCheck = WidgetTree->ConstructWidget<UCheckBox>();
		AutoPlayCheck->SetIsChecked(true);
		AutoPlayCheck->SetContent(CreateText(*WidgetTree, NSLOCTEXT("TSAVPreVis", "LEDAutoPlay", "Auto-play video"), 10, PrimaryTextColor));
		AddVertical(*Right, *AutoPlayCheck, FMargin(0.0f, 7.0f, 0.0f, 0.0f));
	}

	UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>();
	StatusText = CreateText(*WidgetTree, FText::GetEmpty(), 11, SuccessColor, true);
	UHorizontalBoxSlot* StatusSlot = Actions->AddChildToHorizontalBox(StatusText);
	StatusSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	StatusSlot->SetVerticalAlignment(VAlign_Center);
	CreateButtonWidget = CreateButton(*WidgetTree, FText::FromString(TEXT("CREATE WALL")));
	CreateButtonWidget->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::CreateNewClicked);
	ApplyButton = CreateButton(*WidgetTree, FText::FromString(bBackdrop ? TEXT("USE BACKDROP") : TEXT("UPDATE WALL")), FLinearColor(.02f,.26f,.45f));
	ApplyButton->OnClicked.AddDynamic(this, &UTSAVLEDWallConfiguratorWidget::ApplyClicked);
	for (UButton* Button : { CreateButtonWidget.Get(), ApplyButton.Get() })
	{
		if (bBackdrop && Button == CreateButtonWidget.Get()) continue;
		if (UHorizontalBoxSlot* LayoutSlot = Actions->AddChildToHorizontalBox(Button))
		{
			LayoutSlot->SetPadding(FMargin(8, 0, 0, 0));
		}
	}
	AddVertical(*Page, *Actions, FMargin(0,10,0,0));

	ensureMsgf(Fields.Num() == FieldCount, TEXT("LED configurator field order changed (%d/%d)."), Fields.Num(), FieldCount);
	RefreshAssetOptions();
	LoadFromWall();
	UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("Runtime full-screen LED wall configurator built."));
}

void UTSAVLEDWallConfiguratorWidget::LoadFromWall()
{
	using namespace TSAVLEDConfigurator::Private;
	if (Fields.Num() != FieldCount) return;
	const bool bEditing = IsValid(ConfiguredWall);
	const ATSAVLEDWall* SourceWall = bEditing ? ConfiguredWall.Get() : GetDefault<ATSAVLEDWall>();
	const UTSAVSceneObjectComponent* SceneObject = bEditing ? SourceWall->FindComponentByClass<UTSAVSceneObjectComponent>() : nullptr;
	ConfiguredId = SceneObject ? SceneObject->ObjectId : FGuid();
	SetFieldText(WallName, SceneObject ? SceneObject->DisplayName.ToString() : TEXT("LED Wall"));
	SetFieldText(PanelWidth, FString::SanitizeFloat(SourceWall->PanelWidthCm));
	SetFieldText(PanelHeight, FString::SanitizeFloat(SourceWall->PanelHeightCm));
	SetFieldText(PanelDepth, FString::SanitizeFloat(SourceWall->WallDepthCm));
	SetFieldText(PanelResolutionX, FString::FromInt(SourceWall->PanelResolutionX));
	SetFieldText(PanelResolutionY, FString::FromInt(SourceWall->PanelResolutionY));
	SetFieldText(Columns, FString::FromInt(SourceWall->Columns));
	SetFieldText(Rows, FString::FromInt(SourceWall->Rows));
	SetFieldText(PanelGap, FString::SanitizeFloat(SourceWall->PanelGapCm));
	SetFieldText(Border, FString::SanitizeFloat(SourceWall->BorderCm));
	SetFieldText(RoundRadius, FString::SanitizeFloat(SourceWall->RoundEdgeRadiusMeters));
	SetFieldText(CabinetWatts, FString::SanitizeFloat(SourceWall->PanelWatts));
	SetFieldText(PowerFactor, FString::SanitizeFloat(SourceWall->PanelPowerFactor));
	SetFieldText(SupplyVolts, FString::SanitizeFloat(SourceWall->CircuitVolts));
	SetFieldText(CircuitCountLimit, FString::FromInt(SourceWall->PanelsPerCircuit));
	ConfirmPowerCheck->SetIsChecked(SourceWall->bPanelPowerConfirmed);
	const bool bStageScreen = bBackdrop || SourceWall->IsA<ATSAVBackdropWall>();
	if (const auto* StageWall=Cast<ATSAVBackdropWall>(SourceWall))
		HeaderDraft=StageWall->GetHeaderRig();
	else HeaderDraft.bBlack=SourceWall->bBlackFlownTruss;
	SupportCombo->ClearOptions();
	SupportCombo->AddOption(TEXT("Fantek FT8045 crank-up towers + F34"));
	SupportCombo->AddOption(bStageScreen ? TEXT("On stage") : TEXT("Ground support (layout only)"));
	SupportCombo->AddOption(bStageScreen ? TEXT("Flown on truss") : TEXT("Flown F34 header"));
	SupportCombo->SetSelectedIndex(SourceWall->bUseFantekTowers ? 0 : SourceWall->bFlown ? 2 : 1);
	RefreshHeaderControls();
	SetFieldText(ColumnSeams, JoinFloatValues(SourceWall->ColumnSeamAnglesDegrees));
	SetFieldText(RowSeams, JoinFloatValues(SourceWall->RowSeamAnglesDegrees));
	SetFieldText(CurvedColumns, JoinEnabledIndices(SourceWall->ColumnInternalCurveEnabled));
	SetFieldText(CurveAnglesA, JoinFloatValues(SourceWall->ColumnInternalCurveAngleADegrees));
	SetFieldText(CurveAnglesB, JoinFloatValues(SourceWall->ColumnInternalCurveAngleBDegrees));
	SetFieldText(FlatRows, JoinEnabledIndices(SourceWall->RowIgnoreInternalColumnCurves));
	SetFieldText(CanvasWidth, FString::FromInt(SourceWall->CanvasResolution.X));
	SetFieldText(CanvasHeight, FString::FromInt(SourceWall->CanvasResolution.Y));
	SetFieldText(CanvasX, FString::FromInt(SourceWall->CanvasPosition.X));
	SetFieldText(CanvasY, FString::FromInt(SourceWall->CanvasPosition.Y));
	SetFieldText(EmissiveStrength, FString::SanitizeFloat(SourceWall->EmissiveStrength));
	SetFieldText(SubpixelStrength, FString::SanitizeFloat(SourceWall->SubpixelStrength));

	LayoutColumns = FMath::Clamp(SourceWall->Columns, 1, 64);
	LayoutRows = FMath::Clamp(SourceWall->Rows, 1, 64);
	PanelGrid->ClearChildren();
	PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square, LayoutColumns * LayoutRows);
	for (int32 I=0; I<FMath::Min(PanelEdgeStyles.Num(), SourceWall->PanelEdgeStyles.Num()); ++I)
		PanelEdgeStyles[I] = SourceWall->PanelEdgeStyles[I];
	PanelBends = SourceWall->PanelBends;
	CabinetPixelOffsets=SourceWall->CabinetPixelOffsets;
	CabinetDataLinks=SourceWall->CabinetDataLinks;
	PanelBends.SetNum(LayoutColumns * LayoutRows);
	StylesBeforeBlank = SourceWall->StylesBeforeBlank;
	SelectionBeforeDrag.Reset();
	SelectionAnchor = FIntPoint::NoneValue;
	MappingCheck->SetIsChecked(!bEditing || SourceWall->bUseCanvasMapping);
	if (!bEditing)
	{
		const auto Size=SourceWall->GetWallResolutionPixels();
		SetFieldText(CanvasWidth,FString::FromInt(FMath::Max(Size.X,1920)));
		SetFieldText(CanvasHeight,FString::FromInt(FMath::Max(Size.Y,1080)));
	}
	PanelSelection.Init(false, LayoutColumns * LayoutRows);
	if (LinkPatternCombo)
	{
		LinkPatternCombo->SetSelectedIndex(SourceWall->LinkPattern == ETSAVLEDLinkPattern::RowsLeftToRight ? 0 : 1);
	}
	if (SubpixelCombo)
	{
		SubpixelCombo->SetSelectedIndex(static_cast<int32>(SourceWall->SubpixelLayout));
	}
	if (ShowSeamsCheck)
	{
		ShowSeamsCheck->SetIsChecked(SourceWall->bShowPanelSeams);
	}
	if (AutoPlayCheck)
	{
		AutoPlayCheck->SetIsChecked(SourceWall->bAutoPlay);
	}

	if (PanelPresetCombo)
	{
		int32 PresetIndex = 0;
		if (SourceWall->bUsePanelDefinition && SourceWall->PanelDefinition)
		{
			const int32 Found = AvailablePanelDefinitions.IndexOfByKey(SourceWall->PanelDefinition);
			PresetIndex = Found == INDEX_NONE ? 0 : Found + 1;
		}
		PanelPresetCombo->SetSelectedIndex(PresetIndex);
		if (PresetIndex > 0)
		{
			// Resolve the preset's cabinet sizes without replacing a saved
			// override for branch limits or cabinet power.
			SetFieldText(PanelWidth, FString::SanitizeFloat(SourceWall->GetEffectivePanelWidthCm()));
			SetFieldText(PanelHeight, FString::SanitizeFloat(SourceWall->GetEffectivePanelHeightCm()));
			SetFieldText(PanelDepth, FString::SanitizeFloat(SourceWall->GetEffectivePanelDepthCm()));
			SetFieldText(Border, FString::SanitizeFloat(SourceWall->PanelDefinition->BezelCm));
			const FIntPoint Pixels = SourceWall->GetEffectivePanelResolution();
			SetFieldText(PanelResolutionX, FString::FromInt(Pixels.X));
			SetFieldText(PanelResolutionY, FString::FromInt(Pixels.Y));
		}
	}

	RefreshRouteOptions();
	if (SwitcherCombo)
	{
		// New walls follow the house feed. Editing an existing Direct wall must
		// preserve its routing until the operator explicitly changes it.
		int32 SwitcherIndex = !bEditing && !AvailableSwitchers.IsEmpty() ? 1 : 0;
		if (SourceWall->bUseVideoSwitcher && SourceWall->GetVideoSwitcher())
		{
			const int32 Found = AvailableSwitchers.IndexOfByKey(SourceWall->GetVideoSwitcher());
			SwitcherIndex = Found == INDEX_NONE ? 0 : Found + 1;
		}
		SwitcherCombo->SetSelectedIndex(SwitcherIndex);
	}
	if (VideoBusCombo)
	{
		const int32 BusIndex = VideoBusCombo->FindOptionIndex(SourceWall->VideoBusName.ToString());
		VideoBusCombo->SetSelectedIndex(BusIndex == INDEX_NONE ? 0 : BusIndex);
	}
	if (MediaSourceCombo)
	{
		const int32 Found = AvailableMediaSources.IndexOfByKey(SourceWall->MediaSource.Get());
		MediaSourceCombo->SetSelectedIndex(Found == INDEX_NONE ? 0 : Found + 1);
	}

	EditingWallText->SetText(bBackdrop ? FText::FromString(TEXT("EVENT SETUP")) :
		bEditing ? FText::Format(NSLOCTEXT("TSAVPreVis", "LEDEditingWall", "EDITING  {0}"), GetObjectDisplayName(ConfiguredWall)) : FText::FromString(TEXT("NEW WALL")));
	SetStatus(FText::FromString(bBackdrop ? TEXT("Use backdrop returns your settings to the wizard. Cancel discards these edits.") :
		bEditing ? TEXT("Update this wall or create a separate copy. Back discards unapplied edits.") : TEXT("Create adds this draft to your event. Back cancels it.")), true);
	UpdateControls();
	RebuildPanelGrid();
	RefreshPanelFields();
	RefreshSummaryAndCanvas();
	UpdateUndoRedoButtons();
}

void UTSAVLEDWallConfiguratorWidget::ReadShape(FTSAVLEDShape& Shape) const
{
	using namespace TSAVLEDConfigurator::Private;
	Shape.Columns = LayoutColumns;
	Shape.bAudienceOrder = bBackdrop || (IsValid(ConfiguredWall) && ConfiguredWall->IsA<ATSAVBackdropWall>());
	Shape.Rows = LayoutRows;
	Shape.PanelWidthCm = GetFloatField(PanelWidth, 50.f);
	Shape.PanelHeightCm = GetFloatField(PanelHeight, 50.f);
	Shape.WallDepthCm = GetFloatField(PanelDepth, 12.f);
	Shape.PanelGapCm = GetFloatField(PanelGap, 0.f);
	Shape.BorderCm = GetFloatField(Border, 0.f);
	Shape.RoundEdgeRadiusMeters = GetFloatField(RoundRadius, .5f);
	Shape.ColumnSeamAnglesDegrees = ParseAngles(GetFieldText(ColumnSeams), LayoutColumns - 1);
	Shape.RowSeamAnglesDegrees = ParseAngles(GetFieldText(RowSeams), LayoutRows - 1);
	Shape.ColumnInternalCurveEnabled = ParseEnabledIndices(GetFieldText(CurvedColumns), LayoutColumns);
	Shape.ColumnInternalCurveAngleADegrees = ParseAngles(GetFieldText(CurveAnglesA), LayoutColumns);
	Shape.ColumnInternalCurveAngleBDegrees = ParseAngles(GetFieldText(CurveAnglesB), LayoutColumns);
	Shape.RowIgnoreInternalColumnCurves = ParseEnabledIndices(GetFieldText(FlatRows), LayoutRows);
	Shape.PanelEdgeStyles = PanelEdgeStyles;
	Shape.PanelEdgeStyles.SetNum(LayoutColumns * LayoutRows);
	Shape.StylesBeforeBlank = StylesBeforeBlank;
	Shape.PanelBends = PanelBends;
	Shape.CabinetPixelOffsets=CabinetPixelOffsets;
	Shape.CabinetDataLinks=CabinetDataLinks;
	if (!PanelBends.ContainsByPredicate([](const FTSAVLEDPanelBend& Bend){ return Bend.bEnabled; }))
		Shape.PanelBends.Reset();
}

void UTSAVLEDWallConfiguratorWidget::RefreshHeaderControls()
{
	if (!HeaderControls) return;
	if (!SupportCombo || SupportCombo->GetSelectedIndex()!=2 || !IsValid(ConfiguredWall) || !ConfiguredWall->IsA<ATSAVBackdropWall>())
	{
		HeaderControls->SetContent(FTSAVF34Panel::TrussColor(HeaderDraft.bBlack,
			[this]{RefreshSummaryAndCanvas();}));
		return;
	}
	HeaderControls->SetContent(FTSAVF34Panel::Build(HeaderDraft,
		[this]{RefreshSummaryAndCanvas();},[this]{return HeaderWidthCm;},nullptr,true));
}

void UTSAVLEDWallConfiguratorWidget::RefreshCurvePreview()
{
	if (!CurvePreview || !CurvePreview->GetContent() || Fields.Num() != TSAVLEDConfigurator::Private::FieldCount) return;
	FTSAVLEDShape Shape;
	ReadShape(Shape);
	if (HeaderControls && SupportCombo)
	{
		const bool bShow=SupportCombo->GetSelectedIndex()==2 || SupportCombo->GetSelectedIndex()==0;
		HeaderControls->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (bShow && Shape.bAudienceOrder)
		{
			TArray<FVector2D> Trace;
			const FBox Box=ATSAVLEDWall::MeasureWall(Shape,Trace);
			HeaderWidthCm=Box.IsValid ? Box.GetSize().Y : 0.f;
		}
	}
	int32 Focus = SelectionAnchor.Y * LayoutColumns + SelectionAnchor.X;
	if (!PanelSelection.IsValidIndex(Focus) || !PanelSelection[Focus]) Focus = PanelSelection.IndexOfByKey(true);
	if (Focus == INDEX_NONE)
		Focus = PanelEdgeStyles.IndexOfByPredicate([](auto Style){return Style != ETSAVLEDPanelEdgeStyle::Disabled;});
	const int32 Row = FMath::Max(Focus, 0) / LayoutColumns;
	const int32 Column = FMath::Max(Focus, 0) % LayoutColumns;
	PlanCaption->SetText(FText::FromString(FString::Printf(TEXT("TOP   R%d   /   audience below"), Row + 1)));
	ProfileCaption->SetText(FText::FromString(FString::Printf(TEXT("SIDE   C%d"), Column + 1)));
	StaticCastSharedPtr<TSAVLEDConfigurator::Private::SBendPreview>(CurvePreview->GetContent())->Update(Shape, Row, Column, PanelSelection);
}

void UTSAVLEDWallConfiguratorWidget::ApplyFieldsToWall(ATSAVLEDWall& Wall)
{
	using namespace TSAVLEDConfigurator::Private;
	int32 DraftColumns = 1;
	int32 DraftRows = 1;
	ReadAndValidateDimensions(DraftColumns, DraftRows);
	ResizeLayoutData(DraftColumns, DraftRows);

	const int32 PresetIndex = PanelPresetCombo ? PanelPresetCombo->GetSelectedIndex() : 0;
	UTSAVLEDPanelDefinition* Definition = PresetIndex > 0 && AvailablePanelDefinitions.IsValidIndex(PresetIndex - 1)
		? AvailablePanelDefinitions[PresetIndex - 1] : nullptr;
	Wall.bUseFantekTowers = SupportCombo->GetSelectedIndex() == 0;
	Wall.bFlown = SupportCombo->GetSelectedIndex() == 2;
	if (auto* StageWall=Cast<ATSAVBackdropWall>(&Wall)) StageWall->SetHeaderRig(HeaderDraft);
	else Wall.bBlackFlownTruss=HeaderDraft.bBlack;
	Wall.PanelWatts = GetFloatField(CabinetWatts, Wall.PanelWatts);
	Wall.PanelPowerFactor = GetFloatField(PowerFactor, Wall.PanelPowerFactor);
	Wall.CircuitVolts = GetFloatField(SupplyVolts, Wall.CircuitVolts);
	Wall.PanelsPerCircuit = GetIntField(CircuitCountLimit, Wall.PanelsPerCircuit);
	Wall.bPanelPowerConfirmed = ConfirmPowerCheck->IsChecked();
	FTSAVLEDShape Shape;
	ReadShape(Shape);
	Shape.ApplyShape(Wall);
	Wall.PanelDefinition = Definition;
	Wall.bUsePanelDefinition = Definition != nullptr;
	Wall.PanelResolutionX = FMath::Max(GetIntField(PanelResolutionX, Wall.PanelResolutionX), 1);
	Wall.PanelResolutionY = FMath::Max(GetIntField(PanelResolutionY, Wall.PanelResolutionY), 1);
	Wall.bShowPanelSeams = ShowSeamsCheck && ShowSeamsCheck->IsChecked();
	Wall.LinkPattern = LinkPatternCombo && LinkPatternCombo->GetSelectedIndex() == 0
		? ETSAVLEDLinkPattern::RowsLeftToRight : ETSAVLEDLinkPattern::RowsSerpentine;
	Wall.CanvasResolution = FIntPoint(FMath::Max(GetIntField(CanvasWidth, 4096), 1), FMath::Max(GetIntField(CanvasHeight, 2160), 1));
	Wall.CanvasPosition = FIntPoint(FMath::Max(GetIntField(CanvasX, 0), 0), FMath::Max(GetIntField(CanvasY, 0), 0));
	Wall.bUseCanvasMapping = MappingCheck->IsChecked();
	Wall.EmissiveStrength = FMath::Max(GetFloatField(EmissiveStrength, Wall.EmissiveStrength), 0.0f);
	Wall.SubpixelLayout = static_cast<ETSAVLEDSubpixelLayout>(FMath::Clamp(SubpixelCombo ? SubpixelCombo->GetSelectedIndex() : 0, 0, 3));
	Wall.SubpixelStrength = FMath::Clamp(GetFloatField(SubpixelStrength, Wall.SubpixelStrength), 0.0f, 1.0f);
	if (AutoPlayCheck) Wall.bAutoPlay = AutoPlayCheck->IsChecked();

	if (bBackdrop)
	{
		if (!Wall.bUseCanvasMapping && Wall.CabinetPixelOffsets.IsEmpty() && Wall.CanvasPosition==FIntPoint::ZeroValue)
			Wall.CanvasResolution = Wall.GetWallResolutionPixels();
		Wall.RebuildPanelLayout();
		return;
	}

	const int32 SwitcherIndex = SwitcherCombo ? SwitcherCombo->GetSelectedIndex() : 0;
	if (SwitcherIndex > 0 && AvailableSwitchers.IsValidIndex(SwitcherIndex - 1))
	{
		const FName BusName(*(VideoBusCombo ? VideoBusCombo->GetSelectedOption() : FString(TEXT("Program"))));
		Wall.SetVideoRoute(AvailableSwitchers[SwitcherIndex - 1], BusName);
	}
	else
	{
		Wall.ClearVideoRoute();
		const int32 SourceIndex = MediaSourceCombo ? MediaSourceCombo->GetSelectedIndex() : 0;
		Wall.MediaSource = SourceIndex > 0 && AvailableMediaSources.IsValidIndex(SourceIndex - 1)
			? AvailableMediaSources[SourceIndex - 1] : nullptr;
	}

	Wall.RebuildPanelLayout();
	Wall.RefreshMedia();
}

void UTSAVLEDWallConfiguratorWidget::ResizeLayoutData(int32 NewColumns, int32 NewRows)
{
	using namespace TSAVLEDConfigurator::Private;
	NewColumns = FMath::Clamp(NewColumns, 1, 64);
	NewRows = FMath::Clamp(NewRows, 1, 64);
	if (LayoutColumns == NewColumns && LayoutRows == NewRows && PanelEdgeStyles.Num() == NewColumns*NewRows) return;
	// Trim or extend existing bends along with the grid. A shorter design
	// must not silently regain old seam angles when enlarged again.
	FTSAVBackdropSpec Spec;
	ReadShape(Spec);
	Spec.PanelResolutionX=GetIntField(PanelResolutionX,128);
	Spec.PanelResolutionY=GetIntField(PanelResolutionY,128);
	Spec.Resize(NewColumns, NewRows);
	SetFieldText(ColumnSeams, JoinFloatValues(Spec.ColumnSeamAnglesDegrees));
	SetFieldText(RowSeams, JoinFloatValues(Spec.RowSeamAnglesDegrees));
	SetFieldText(CurvedColumns, JoinEnabledIndices(Spec.ColumnInternalCurveEnabled));
	SetFieldText(CurveAnglesA, JoinFloatValues(Spec.ColumnInternalCurveAngleADegrees));
	SetFieldText(CurveAnglesB, JoinFloatValues(Spec.ColumnInternalCurveAngleBDegrees));
	SetFieldText(FlatRows, JoinEnabledIndices(Spec.RowIgnoreInternalColumnCurves));
	TArray<bool> NewSelection;
	NewSelection.Init(false, NewColumns * NewRows);
	for (int32 Row = 0; Row < FMath::Min(LayoutRows, NewRows); ++Row)
	{
		for (int32 Column = 0; Column < FMath::Min(LayoutColumns, NewColumns); ++Column)
		{
			const int32 OldIndex = Row * LayoutColumns + Column;
			const int32 NewIndex = Row * NewColumns + Column;
			if (PanelSelection.IsValidIndex(OldIndex))
			{
				NewSelection[NewIndex] = PanelSelection[OldIndex];
			}
		}
	}
	LayoutColumns = NewColumns;
	LayoutRows = NewRows;
	PanelEdgeStyles = MoveTemp(Spec.PanelEdgeStyles);
	PanelBends = MoveTemp(Spec.PanelBends);
	CabinetPixelOffsets=MoveTemp(Spec.CabinetPixelOffsets);
	CabinetDataLinks=MoveTemp(Spec.CabinetDataLinks);
	PanelBends.SetNum(NewColumns * NewRows);
	StylesBeforeBlank = MoveTemp(Spec.StylesBeforeBlank);
	PanelSelection = MoveTemp(NewSelection);
	SelectionBeforeDrag.Reset();
	if (SelectionAnchor.X >= NewColumns || SelectionAnchor.Y >= NewRows) SelectionAnchor = FIntPoint::NoneValue;
	PanelGrid->ClearChildren();
	RebuildPanelGrid();
	RefreshPanelFields();
}

void UTSAVLEDWallConfiguratorWidget::RebuildPanelGrid()
{
	using namespace TSAVLEDConfigurator::Private;
	if (!PanelGrid || !WidgetTree || PanelEdgeStyles.Num()!=LayoutRows*LayoutColumns || PanelSelection.Num()!=PanelEdgeStyles.Num())
	{
		return;
	}
	// Keep the same buttons while selecting or painting, including on large 64 x 64 walls.
	// Signal order can change independently of visual order and skips disabled positions.
	PanelCellCount = LayoutRows * LayoutColumns;
	CellColors.SetNumUninitialized(PanelCellCount);
	const bool bBuild = PanelGrid->GetChildrenCount() != PanelCellCount;
	if (bBuild) PanelGrid->ClearChildren();
	const bool bSerpentine = LinkPatternCombo && LinkPatternCombo->GetSelectedIndex() != 0;
	const bool bShowCircuits = CircuitViewCheck && CircuitViewCheck->IsChecked();
	const int32 Group = FMath::Clamp(GetIntField(CircuitCountLimit, 8), 1, 4096);
	const float Watts = GetFloatField(CabinetWatts, 0);
	const FLinearColor BranchColors[] = {
		{.025f, .23f, .28f}, {.22f, .135f, .32f}, {.05f, .24f, .14f}, {.34f, .155f, .04f}
	};
	int32 LinkIndex = 0;
	for (int32 Row = 0; Row < LayoutRows; ++Row)
	{
		int32 Links[64] = {};
		for (int32 Position = 0; Position < LayoutColumns; ++Position)
		{
			const int32 Column = bSerpentine && (Row % 2 == 1) ? LayoutColumns - Position - 1 : Position;
			if (PanelEdgeStyles[Row*LayoutColumns + Column] != ETSAVLEDPanelEdgeStyle::Disabled)
				Links[Column] = ++LinkIndex;
		}
		for (int32 Column = 0; Column < LayoutColumns; ++Column)
		{
			const int32 Index = Row * LayoutColumns + Column;
			const ETSAVLEDPanelEdgeStyle Style = PanelEdgeStyles[Index];
			const bool bSelected = PanelSelection[Index];
			UTSAVLEDPanelCellButton* Cell;
			if (bBuild)
			{
				Cell = WidgetTree->ConstructWidget<UTSAVLEDPanelCellButton>();
				Cell->InitializeCell(Column, Row);
				Cell->OnCellClicked.AddUniqueDynamic(this, &UTSAVLEDWallConfiguratorWidget::HandlePanelCellClicked);
				Cell->SetContent(CreateText(*WidgetTree, FText::GetEmpty(), 8, PrimaryTextColor));
				UUniformGridSlot* CellSlot = PanelGrid->AddChildToUniformGrid(Cell, Row, Column);
				CellSlot->SetHorizontalAlignment(HAlign_Fill);
				CellSlot->SetVerticalAlignment(VAlign_Fill);
			}
			else
			{
				Cell = CastChecked<UTSAVLEDPanelCellButton>(PanelGrid->GetChildAt(Index));
			}
			const bool bEmpty = Style == ETSAVLEDPanelEdgeStyle::Disabled;
			const int32 Branch = bEmpty ? 0 : 1 + (Links[Column] - 1) / Group;
			const FLinearColor Color = bEmpty ? FLinearColor(0.035f, 0.035f, 0.04f, 0.9f)
				: bShowCircuits ? BranchColors[(Branch - 1) % 4]
				: (Style == ETSAVLEDPanelEdgeStyle::Square ? RaisedColor : FLinearColor(0.42f, 0.24f, 0.06f));
			CellColors[Index] = Color;
			Cell->SetBackgroundColor(bSelected ? SelectedColor : Color);
			auto* Label = CastChecked<UTextBlock>(Cell->GetContent());
			FString Caption = bEmpty ? FString(TEXT("EMPTY"))
				: bShowCircuits ? FString::Printf(TEXT("C%d\n#%d"), Branch, Links[Column])
				: FString::Printf(TEXT("#%d\n%s"), Links[Column], GetStyleAbbreviation(Style));
			FString Tip = FString::Printf(TEXT("Row %d, column %d   |   "), Row + 1, Column + 1);
			Tip += bEmpty ? FString(TEXT("Opening. Select Restore to fill."))
				: FString::Printf(TEXT("Link %d   |   Circuit %d   |   %.1f W"), Links[Column], Branch, Watts);
			if (!bEmpty && CabinetDataLinks.IsValidIndex(Index) && CabinetDataLinks[Index].X>0)
			{
				const FIntPoint Link=CabinetDataLinks[Index];
				Tip += FString::Printf(TEXT("\nPort %d   |   Cabinet %d"),Link.X,Link.Y);
				if (!bShowCircuits) Caption=FString::Printf(TEXT("P%d.%d\n%s"),Link.X,Link.Y,GetStyleAbbreviation(Style));
			}
			if (PanelBends.IsValidIndex(Index) && PanelBends[Index].bEnabled)
			{
				const auto& Bend = PanelBends[Index];
				Caption += TEXT("*");
				Tip += FString::Printf(TEXT("\nTurn %.1f   Tilt %.1f   Curve A %.1f   B %.1f deg"),
					Bend.Yaw, Bend.Pitch, Bend.CurveA, Bend.CurveB);
			}
			Cell->SetToolTipText(FText::FromString(Tip));
			if (Label->GetText().ToString() != Caption) Label->SetText(FText::FromString(Caption));
			Label->SetColorAndOpacity(bEmpty ? MutedTextColor : PrimaryTextColor);
		}
	}
	RefreshSelectionCount();
}

void UTSAVLEDWallConfiguratorWidget::RefreshSelectionCount()
{
	int32 SelectedCount = 0;
	for (const bool bSelected : PanelSelection)
	{
		SelectedCount += bSelected ? 1 : 0;
	}
	if (SelectionStatusText)
	{
		SelectionStatusText->SetText(FText::Format(NSLOCTEXT("TSAVPreVis", "LEDSelectionCount", "{0} selected / {1} cabinets"),
			FText::AsNumber(SelectedCount), FText::AsNumber(PanelCellCount)));
	}
}

void UTSAVLEDWallConfiguratorWidget::RefreshSummaryAndCanvas()
{
	using namespace TSAVLEDConfigurator::Private;
	RefreshCurvePreview();
	if (bBackdrop && MappingCheck && !MappingCheck->IsChecked())
	{
		const FIntPoint Pixels = GetDraftWallResolution();
		SetFieldText(CanvasWidth, FString::FromInt(Pixels.X));
		SetFieldText(CanvasHeight, FString::FromInt(Pixels.Y));
		SetFieldText(CanvasX, TEXT("0"));
		SetFieldText(CanvasY, TEXT("0"));
	}
	if (SummaryText)
	{
		SummaryText->SetText(GetWallSummary());
	}
	if (PowerSummaryText)
	{
		int32 Active = 0;
		for (const auto Style : PanelEdgeStyles)
			if (Style != ETSAVLEDPanelEdgeStyle::Disabled) ++Active;
		const int32 Limit = GetIntField(CircuitCountLimit, 0);
		const double Watts = GetFloatField(CabinetWatts,0);
		const double Supply = GetFloatField(SupplyVolts,0);
		const double Factor = GetFloatField(PowerFactor,0);
		FString Summary;
		bool bWarning = true;
		if (Limit > 0 && Limit <= 4096 && Watts >= 1 && Watts <= 10000 &&
			Factor >= .01f && Factor <= 1. && Supply >= 1 && Supply <= 1000)
		{
			const int32 Branches = FMath::DivideAndRoundUp(Active,Limit);
			const double PerCabinet = Watts / (Supply * Factor);
			bWarning = !ConfirmPowerCheck->IsChecked();
			Summary = FString::Printf(TEXT("%s%.2f kW total   |   %d circuits\n%.2f A per cabinet   |   %.2f A peak branch"),
				bWarning ? TEXT("Estimate   ") : TEXT(""), Active*Watts/1000., Branches, PerCabinet, FMath::Min(Limit,Active)*PerCabinet);
			if (Branches > 1 && Active % Limit != 0)
				Summary += FString::Printf(TEXT("\nLast circuit   %d cabinets, %.2f A"), Active % Limit, (Active % Limit)*PerCabinet);
		}
		else Summary = TEXT("Check the cabinet and circuit inputs.");
		PowerSummaryText->SetText(FText::FromString(Summary));
		PowerSummaryText->SetColorAndOpacity(bWarning ? FLinearColor(1.f,.57f,.14f) : PrimaryTextColor);
	}
	if (SupportSummaryText && SupportCombo)
	{
		bool bWarning=false;
		const bool bStageScreen = bBackdrop || (IsValid(ConfiguredWall) && ConfiguredWall->IsA<ATSAVBackdropWall>());
		FString Summary=TEXT("Layout only. Ground support hardware is excluded from the equipment list.");
		if (bStageScreen) Summary=TEXT("Supported by the stage deck. Confirm the active cabinets fit the deck.");
		if (bBackdrop) Summary=TEXT("Centered on the stage deck. Set the back edge inset in event setup.");
		if (SupportCombo->GetSelectedIndex()!=1)
		{
			int32 Bars=0;
			for(int32 C=0;C<LayoutColumns;++C)
				for(int32 I=C;I<PanelEdgeStyles.Num();I+=LayoutColumns)
					if(PanelEdgeStyles[I]!=ETSAVLEDPanelEdgeStyle::Disabled){++Bars;break;}
			const TCHAR* Header = HeaderDraft.bBlack ? TEXT("Black F34 truss") : TEXT("Silver F34 truss");
			Summary=FString::Printf(TEXT("%s   |   %d fly bars, %d shackles, %d GAC Flex steel-core spansets"),Header,Bars,Bars,Bars);
			Summary+=SupportCombo->GetSelectedIndex()==2
				? (bStageScreen ? TEXT("\nSet the backdrop truss and motors below.") : TEXT("\nReview the overhead picks in Show Planner > Truss & motors."))
				: TEXT("\nTwo towers. Review the hardware in Show Planner > Truss & motors.");
		}
		if (SupportCombo->GetSelectedIndex()==0 && !bBackdrop)
		{
			const FTransform Placement = IsValid(ConfiguredWall) ? ConfiguredWall->GetActorTransform() : MakePlacementTransform();
			const double Top = Placement.GetLocation().Z + FMath::Abs(Placement.GetScale3D().Z) *
				(LayoutRows * GetFloatField(PanelHeight,50.f) * .5 + GetFloatField(Border,0.f));
			if (Top > 745.)
			{
				Summary += TEXT("\nTower travel exceeded. Lower the wall or revise its support.");
				bWarning = true;
			}
		}
		SupportSummaryText->SetText(FText::FromString(Summary));
		SupportSummaryText->SetColorAndOpacity(bWarning ? FLinearColor(1.f,.57f,.14f) : PrimaryTextColor);
	}
	const bool bFits = DoesScreenFitCanvas();
	if (CanvasStatusText)
	{
		CanvasStatusText->SetText(GetCanvasStatus());
		CanvasStatusText->SetColorAndOpacity(bFits ? SuccessColor : ErrorColor);
	}
	if (CanvasPreview)
	{
		const bool bMapped=MappingCheck->IsChecked();
		if (auto* Box=CanvasPreview->GetParent()) Box->SetVisibility(bMapped?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
		if (bMapped) CanvasPreview->SetContent(FTSAVPixelMap::Preview(PixelDraft()));
	}
	UpdateUndoRedoButtons();
}

void UTSAVLEDWallConfiguratorWidget::RefreshAssetOptions()
{
	if (!PanelPresetCombo)
	{
		return;
	}
	AvailablePanelDefinitions.Reset();
	AvailableMediaSources.Reset();
	PanelPresetCombo->ClearOptions();
	PanelPresetCombo->AddOption(TEXT("Custom cabinet"));

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& Registry = AssetRegistryModule.Get();
	FARFilter PanelFilter;
	PanelFilter.ClassPaths.Add(UTSAVLEDPanelDefinition::StaticClass()->GetClassPathName());
	PanelFilter.bRecursiveClasses = true;
	TArray<FAssetData> PanelAssets;
	Registry.GetAssets(PanelFilter, PanelAssets);
	for (const FAssetData& Asset : PanelAssets)
	{
		if (UTSAVLEDPanelDefinition* Definition = Cast<UTSAVLEDPanelDefinition>(Asset.GetAsset()))
		{
			AvailablePanelDefinitions.Add(Definition);
			FString Label = Definition->ModelName.IsEmpty() ? Asset.AssetName.ToString() : Definition->ModelName;
			if (PanelPresetCombo->FindOptionIndex(Label) != INDEX_NONE) Label += FString::Printf(TEXT(" (%d)"), AvailablePanelDefinitions.Num());
			PanelPresetCombo->AddOption(Label);
		}
	}

	PanelPresetCombo->SetSelectedIndex(0);
	if (!MediaSourceCombo) return;
	MediaSourceCombo->ClearOptions();
	MediaSourceCombo->AddOption(TEXT("None"));
	FARFilter MediaFilter;
	MediaFilter.ClassPaths.Add(UMediaSource::StaticClass()->GetClassPathName());
	MediaFilter.bRecursiveClasses = true;
	TArray<FAssetData> MediaAssets;
	Registry.GetAssets(MediaFilter, MediaAssets);
	for (const FAssetData& Asset : MediaAssets)
	{
		if (UMediaSource* Source = Cast<UMediaSource>(Asset.GetAsset()))
		{
			AvailableMediaSources.Add(Source);
			MediaSourceCombo->AddOption(Asset.AssetName.ToString());
		}
	}
	MediaSourceCombo->SetSelectedIndex(0);
}

void UTSAVLEDWallConfiguratorWidget::RefreshRouteOptions()
{
	if (!SwitcherCombo || bBackdrop)
	{
		return;
	}
	AvailableSwitchers.Reset();
	SwitcherCombo->ClearOptions();
	SwitcherCombo->AddOption(TEXT("Direct Media / NDI Source"));
	if (GetWorld())
	{
		for (TActorIterator<ATSAVVideoSwitcher> It(GetWorld()); It; ++It)
		{
			AvailableSwitchers.Add(*It);
			SwitcherCombo->AddOption(FString::Printf(TEXT("%d. %s"), AvailableSwitchers.Num(), *TSAVLEDConfigurator::Private::GetObjectDisplayName(*It).ToString()));
		}
	}
	SwitcherCombo->SetSelectedIndex(0);
}

void UTSAVLEDWallConfiguratorWidget::UpdateUndoRedoButtons()
{
	if (bBackdrop) return;
	const UTSAVCommandSubsystem* Commands = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;
	if (UndoButton)
	{
		UndoButton->SetIsEnabled(Commands && Commands->CanUndo());
	}
	if (RedoButton)
	{
		RedoButton->SetIsEnabled(Commands && Commands->CanRedo());
	}
}

bool UTSAVLEDWallConfiguratorWidget::ReadAndValidateDimensions(int32& OutColumns, int32& OutRows) const
{
	using namespace TSAVLEDConfigurator::Private;
	OutColumns = GetIntField(Columns, -1);
	OutRows = GetIntField(Rows, -1);
	return OutColumns >= 1 && OutColumns <= 64 && OutRows >= 1 && OutRows <= 64;
}

void UTSAVLEDWallConfiguratorWidget::UpdateControls()
{
	using namespace TSAVLEDConfigurator::Private;
	if (Fields.Num()!=FieldCount || !ApplyButton) return;
	const bool bEditing = IsValid(ConfiguredWall);
	ApplyButton->SetVisibility(bEditing ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	CastChecked<UTextBlock>(CreateButtonWidget->GetContent())->SetText(FText::FromString(bEditing ? TEXT("CREATE COPY") : TEXT("CREATE WALL")));
	for (const int32 Index : { PanelWidth, PanelHeight, PanelDepth, PanelResolutionX, PanelResolutionY, Border })
		Fields[Index]->SetIsEnabled(PanelPresetCombo->GetSelectedIndex() <= 0);
	for (const int32 Index : { CanvasWidth, CanvasHeight, CanvasX, CanvasY })
		Fields[Index]->SetIsEnabled(MappingCheck->IsChecked());
	if (bBackdrop) return;
	const bool bSwitcher = SwitcherCombo->GetSelectedIndex() > 0;
	MediaSourceCombo->SetIsEnabled(!bSwitcher);
	VideoBusCombo->SetIsEnabled(bSwitcher);
}

void UTSAVLEDWallConfiguratorWidget::RouteChanged(FString, ESelectInfo::Type)
{
	UpdateControls();
}

void UTSAVLEDWallConfiguratorWidget::MappingChanged(bool)
{
	UpdateControls();
	RefreshSummaryAndCanvas();
}

void UTSAVLEDWallConfiguratorWidget::PowerEdited(const FText&)
{
	ConfirmPowerCheck->SetIsChecked(false);
	if (PowerSummaryText)
	{
		PowerSummaryText->SetColorAndOpacity(TSAVLEDConfigurator::Private::MutedTextColor);
		PowerSummaryText->SetText(FText::FromString(TEXT("Press Enter to recalculate.")));
	}
}

void UTSAVLEDWallConfiguratorWidget::CircuitViewChanged(bool)
{
	RebuildPanelGrid();
}

void UTSAVLEDWallConfiguratorWidget::LinkChanged(FString, ESelectInfo::Type How)
{
	RefreshHeaderControls();
	RebuildPanelGrid();
	if (How != ESelectInfo::Direct) RefreshSummaryAndCanvas();
}

void UTSAVLEDWallConfiguratorWidget::WideClicked() { SetGridPreset(16,9); }

void UTSAVLEDWallConfiguratorWidget::BendColumnsClicked() { SetUniformBend(TSAVLEDConfigurator::Private::ColumnSeams); }
void UTSAVLEDWallConfiguratorWidget::BendRowsClicked() { SetUniformBend(TSAVLEDConfigurator::Private::RowSeams); }
void UTSAVLEDWallConfiguratorWidget::BendPanelsClicked() { SetUniformBend(TSAVLEDConfigurator::Private::CurvedColumns); }
void UTSAVLEDWallConfiguratorWidget::FlattenClicked() { SetUniformBend(INDEX_NONE); }

void UTSAVLEDWallConfiguratorWidget::SetUniformBend(int32 Target)
{
	using namespace TSAVLEDConfigurator::Private;
	if (!ValidateDraft(false)) return;
	const FString Text = UniformAngle->GetText().ToString().TrimStartAndEnd();
	const float Angle = Target == INDEX_NONE ? 0.f : FCString::Atof(*Text);
	if (Target != INDEX_NONE && (!Text.IsNumeric() || !FMath::IsWithinInclusive(Angle,-90.f,90.f) ||
		!FMath::IsNearlyEqual(Angle,FMath::GridSnap(Angle,.5f))))
	{
		SetStatus(FText::FromString(TEXT("Enter an angle from -90 to 90 in 0.5 degree steps.")), false);
		return;
	}
	if ((Target == ColumnSeams && LayoutColumns < 2) || (Target == RowSeams && LayoutRows < 2))
	{
		SetStatus(FText::FromString(TEXT("A seam needs two neighboring cabinets. Increase the grid size first.")), false);
		return;
	}
	FTSAVBackdropSpec Spec;
	ReadShape(Spec);
	if (Target == RowSeams || Target == INDEX_NONE)
	{
		Spec.RowSeamAnglesDegrees.Init(Angle, LayoutRows - 1);
		SetFieldText(RowSeams, JoinFloatValues(Spec.RowSeamAnglesDegrees));
	}
	if (Target != RowSeams)
	{
		Spec.Bend(Angle, Target == CurvedColumns);
		SetFieldText(ColumnSeams, JoinFloatValues(Spec.ColumnSeamAnglesDegrees));
		SetFieldText(CurvedColumns, JoinEnabledIndices(Spec.ColumnInternalCurveEnabled));
		SetFieldText(CurveAnglesA, JoinFloatValues(Spec.ColumnInternalCurveAngleADegrees));
		SetFieldText(CurveAnglesB, JoinFloatValues(Spec.ColumnInternalCurveAngleBDegrees));
		SetFieldText(FlatRows, TEXT(""));
	}
	RefreshPreviewClicked();
}
void UTSAVLEDWallConfiguratorWidget::StandardClicked() { SetGridPreset(8,4); }
void UTSAVLEDWallConfiguratorWidget::BannerClicked() { SetGridPreset(12,3); }

void UTSAVLEDWallConfiguratorWidget::SetGridPreset(int32 NewColumns, int32 NewRows)
{
	SetFieldText(TSAVLEDConfigurator::Private::Columns, FString::FromInt(NewColumns));
	SetFieldText(TSAVLEDConfigurator::Private::Rows, FString::FromInt(NewRows));
	RefreshPreviewClicked();
}

FTSAVBackdropSpec UTSAVLEDWallConfiguratorWidget::PixelDraft() const
{
	using namespace TSAVLEDConfigurator::Private;
	FTSAVBackdropSpec Draft;
	ReadShape(Draft);
	Draft.PanelResolutionX=FMath::Clamp(GetIntField(PanelResolutionX,128),1,MAX_int32/64);
	Draft.PanelResolutionY=FMath::Clamp(GetIntField(PanelResolutionY,128),1,MAX_int32/64);
	Draft.CanvasResolution={GetIntField(CanvasWidth,1920),GetIntField(CanvasHeight,1080)};
	Draft.CanvasPosition={GetIntField(CanvasX,0),GetIntField(CanvasY,0)};
	Draft.bUseCanvasMapping=MappingCheck->IsChecked();
	Draft.LinkPattern=LinkPatternCombo && LinkPatternCombo->GetSelectedIndex()==0
		? ETSAVLEDLinkPattern::RowsLeftToRight : ETSAVLEDLinkPattern::RowsSerpentine;
	return Draft;
}

void UTSAVLEDWallConfiguratorWidget::OpenPixelMap()
{
	using namespace TSAVLEDConfigurator::Private;
	if (!ValidateDraft(false)) return;
	const FString Screen=bBackdrop ? FString(TEXT("LED backdrop")) : GetFieldText(WallName).TrimStartAndEnd();
	FTSAVPixelMap::Open(GetWorld(),PixelDraft(),[Weak=TWeakObjectPtr<UTSAVLEDWallConfiguratorWidget>(this)](const FTSAVBackdropSpec& Map)
	{
		if (auto* Editor=Weak.Get()) Editor->StagePixelMap(Map);
	},Screen.IsEmpty() ? FString(TEXT("LED wall")) : Screen);
}

void UTSAVLEDWallConfiguratorWidget::StagePixelMap(const FTSAVBackdropSpec& Map)
{
	using namespace TSAVLEDConfigurator::Private;
	if (LayoutColumns!=Map.Columns || LayoutRows!=Map.Rows) return;
	CabinetPixelOffsets=Map.CabinetPixelOffsets;
	CabinetDataLinks=Map.CabinetDataLinks;
	SetFieldText(CanvasWidth,FString::FromInt(Map.CanvasResolution.X));
	SetFieldText(CanvasHeight,FString::FromInt(Map.CanvasResolution.Y));
	SetFieldText(CanvasX,FString::FromInt(Map.CanvasPosition.X));
	SetFieldText(CanvasY,FString::FromInt(Map.CanvasPosition.Y));
	MappingCheck->SetIsChecked(Map.bUseCanvasMapping);
	UpdateControls();
	RefreshSummaryAndCanvas();
	RebuildPanelGrid();
	SetStatus(FText::FromString(bBackdrop ? TEXT("Map and ports staged. Choose Use backdrop to return to event setup.") :
		IsValid(ConfiguredWall) ? TEXT("Map and ports staged. Choose Update wall. Regenerate existing panel runs in Cable paths after rewiring.") :
		TEXT("Map and ports staged. Choose Create wall to save.")),true);
}

void UTSAVLEDWallConfiguratorWidget::FitCanvasClicked()
{
	using namespace TSAVLEDConfigurator::Private;
	int32 W, H;
	if (!ReadAndValidateDimensions(W,H) || GetIntField(PanelResolutionX,0)<1 || GetIntField(PanelResolutionY,0)<1)
	{
		SetStatus(FText::FromString(TEXT("Check the cabinet pixel count and grid size first.")), false);
		return;
	}
	const FIntPoint Size = GetDraftWallResolution();
	CabinetPixelOffsets.Reset();
	SetFieldText(CanvasWidth, FString::FromInt(Size.X));
	SetFieldText(CanvasHeight, FString::FromInt(Size.Y));
	SetFieldText(CanvasX, TEXT("0"));
	SetFieldText(CanvasY, TEXT("0"));
	MappingCheck->SetIsChecked(true);
	UpdateControls();
	RefreshPreviewClicked();
}

void UTSAVLEDWallConfiguratorWidget::FieldCommitted(const FText&, ETextCommit::Type How)
{
	if (How != ETextCommit::OnCleared) RefreshPreviewClicked();
}

bool UTSAVLEDWallConfiguratorWidget::ValidateDraft(bool bRequireFit)
{
	using namespace TSAVLEDConfigurator::Private;
	if (!CommitPanelFields()) return false;
	auto Fail = [this](const TCHAR* Message){ SetStatus(FText::FromString(Message), false); return false; };
	int32 W,H;
	if (!ReadAndValidateDimensions(W,H)) return Fail(TEXT("Enter whole numbers between 1 and 64 for columns and rows."));
	if (GetFloatField(PanelWidth,0)<10 || GetFloatField(PanelHeight,0)<10 || GetFloatField(PanelDepth,0)<1)
		return Fail(TSAVUnits::Feet()?TEXT("Enter at least 3.93701 in for cabinet width and height, and 0.394 in for depth."):TEXT("Enter cabinet width and height of at least 10 cm, and depth of at least 1 cm."));
	if (GetIntField(PanelResolutionX,0)<1 || GetIntField(PanelResolutionY,0)<1 ||
		GetIntField(PanelResolutionX,0)>MAX_int32/64 || GetIntField(PanelResolutionY,0)>MAX_int32/64)
		return Fail(TEXT("Enter positive whole numbers for the cabinet pixel dimensions."));
	if (!FMath::IsWithinInclusive(GetFloatField(CabinetWatts,0),1.f,10000.f))
		return Fail(TEXT("Use 1 to 10,000 watts per cabinet. Check the maximum input rating."));
	if (!FMath::IsWithinInclusive(GetFloatField(PowerFactor,0),.01f,1.f))
		return Fail(TEXT("Use a power factor from 0.01 to 1."));
	if (!FMath::IsWithinInclusive(GetFloatField(SupplyVolts,0),1.f,1000.f))
		return Fail(TEXT("Enter a circuit voltage from 1 to 1,000 V."));
	if (!FMath::IsWithinInclusive(GetIntField(CircuitCountLimit,0),1,4096))
		return Fail(TEXT("Use a whole number from 1 to 4,096 for cabinets per circuit."));
	if (GetFloatField(PanelGap,-1)<0 || GetFloatField(Border,-1)<0 || GetFloatField(RoundRadius,0)<0.5f)
		return Fail(TSAVUnits::Feet()?TEXT("Gap and border must be nonnegative. Use a radius of at least 1.64042 ft."):TEXT("Gap and border must be nonnegative. Use a radius of at least 0.5 m."));
	if (GetFloatField(EmissiveStrength,-1)<0 || !FMath::IsWithinInclusive(GetFloatField(SubpixelStrength,-1),0.f,1.f))
		return Fail(TEXT("Use nonnegative brightness and a subpixel strength from 0 to 1."));
	if (MappingCheck->IsChecked() && (GetIntField(CanvasWidth,0)<1 || GetIntField(CanvasHeight,0)<1 || GetIntField(CanvasX,-1)<0 || GetIntField(CanvasY,-1)<0))
		return Fail(TEXT("Canvas dimensions and offsets must be whole pixels. Use zero or more for both offsets."));
	ResizeLayoutData(W,H);
	RefreshPanelFields();
	RefreshSummaryAndCanvas();
	if (!bRequireFit) return true;
	if (bBackdrop)
	{
		FTSAVBackdropSpec Spec;
		ReadShape(Spec);
		Spec.PanelResolutionX = GetIntField(PanelResolutionX, 0);
		Spec.PanelResolutionY = GetIntField(PanelResolutionY, 0);
		FString Why;
		if (!Spec.Validate(Why)) return Fail(*Why);
	}
	for (const int32 Index : { ColumnSeams, RowSeams, CurveAnglesA, CurveAnglesB, CurvedColumns, FlatRows })
	{
		const bool bIndex = Index==CurvedColumns || Index==FlatRows;
		TArray<FString> Tokens;
		GetFieldText(Index).ParseIntoArray(Tokens,TEXT(","),false);
		const int32 MaxAngles = Index == ColumnSeams ? W-1 : Index == RowSeams ? H-1 : W;
		if (!bIndex && Tokens.Num() > MaxAngles)
		{
			SetStatus(FText::FromString(FString::Printf(TEXT("%s accepts up to %d angles on this grid."),
				*UnitBaseLabels[Index],MaxAngles)),false);
			return false;
		}
		for (const FString& Token : Tokens)
		{
			const FString Value = Token.TrimStartAndEnd();
			if (Value.IsEmpty()) continue;
			if (!Value.IsNumeric()) return Fail(TEXT("Use comma-separated numbers for curves and row or column overrides."));
			const double Number = FCString::Atod(*Value);
			if (bIndex && (Number<1 || Number>(Index==CurvedColumns?W:H) || Number!=FMath::FloorToDouble(Number)))
				return Fail(TEXT("Check curved columns and flat rows. Numbers start at 1 and must fit the current grid."));
			if (!bIndex && (!FMath::IsWithinInclusive(Number,-90.0,90.0) || !FMath::IsNearlyEqual(Number,FMath::GridSnap(Number,.5))))
				return Fail(TEXT("Use curve and seam angles from -90 to 90 in 0.5 degree steps."));
		}
	}
	if (!PanelEdgeStyles.ContainsByPredicate([](ETSAVLEDPanelEdgeStyle Style){return Style!=ETSAVLEDPanelEdgeStyle::Disabled;}))
		return Fail(TEXT("Keep at least one cabinet. Select a slot and click Restore to fill it."));
	if (SupportCombo->GetSelectedIndex()==2 && IsValid(ConfiguredWall) && ConfiguredWall->IsA<ATSAVBackdropWall>())
	{
		FString Error;
		if (!ATSAVBackdropWall::ValidateHeader(HeaderDraft,HeaderWidthCm,Error)) return Fail(*Error);
	}
	if (!DoesScreenFitCanvas()) { SetStatus(GetCanvasStatus(),false); return false; }
	return true;
}

bool UTSAVLEDWallConfiguratorWidget::DoesScreenFitCanvas() const
{
	using namespace TSAVLEDConfigurator::Private;
	if (!MappingCheck->IsChecked()) return true;
	return FTSAVLEDShape::PixelMapFits(LayoutColumns,LayoutRows,{GetIntField(PanelResolutionX,0),GetIntField(PanelResolutionY,0)},
		{GetIntField(CanvasWidth,0),GetIntField(CanvasHeight,0)},{GetIntField(CanvasX,-1),GetIntField(CanvasY,-1)},
		CabinetPixelOffsets,PanelEdgeStyles);
}

FIntPoint UTSAVLEDWallConfiguratorWidget::GetDraftWallResolution() const
{
	using namespace TSAVLEDConfigurator::Private;
	return FIntPoint(
		FMath::Clamp(GetIntField(Columns, LayoutColumns), 1, 64) * FMath::Clamp(GetIntField(PanelResolutionX, 1), 1, MAX_int32/64),
		FMath::Clamp(GetIntField(Rows, LayoutRows), 1, 64) * FMath::Clamp(GetIntField(PanelResolutionY, 1), 1, MAX_int32/64));
}

FText UTSAVLEDWallConfiguratorWidget::GetWallSummary() const
{
	using namespace TSAVLEDConfigurator::Private;
	const int32 DraftColumns = FMath::Clamp(GetIntField(Columns, LayoutColumns), 1, 64);
	const int32 DraftRows = FMath::Clamp(GetIntField(Rows, LayoutRows), 1, 64);
	const FIntPoint Resolution = GetDraftWallResolution();
	int32 EmptyCount = 0;
	int32 ShapedCount = 0;
	for (const ETSAVLEDPanelEdgeStyle Style : PanelEdgeStyles)
	{
		EmptyCount += Style == ETSAVLEDPanelEdgeStyle::Disabled ? 1 : 0;
		ShapedCount += Style != ETSAVLEDPanelEdgeStyle::Square && Style != ETSAVLEDPanelEdgeStyle::Disabled ? 1 : 0;
	}
	const float CabinetW = GetFloatField(PanelWidth,50.f);
	const float CabinetH = GetFloatField(PanelHeight,50.f);
	const float W = DraftColumns * CabinetW + 2*GetFloatField(Border,0.f);
	const float H = DraftRows * CabinetH + 2*GetFloatField(Border,0.f);
	return FText::FromString(FString::Printf(TEXT("%d active / %d empty / %d shaped    |    %d x %d pixels\nFlat size with border   %.2f x %.2f %s\nPixel pitch   %.4f x %.4f %s"),
		FMath::Max(DraftColumns * DraftRows - EmptyCount, 0), EmptyCount, ShapedCount, Resolution.X, Resolution.Y,
		TSAVUnits::ToDisplay(W),TSAVUnits::ToDisplay(H),TSAVUnits::DistanceUnit(),CabinetW*(TSAVUnits::Feet()?1./2.54:10.)*DraftColumns/Resolution.X,CabinetH*(TSAVUnits::Feet()?1./2.54:10.)*DraftRows/Resolution.Y,TSAVUnits::Feet()?TEXT("in"):TEXT("mm")));
}

FText UTSAVLEDWallConfiguratorWidget::GetCanvasStatus() const
{
	using namespace TSAVLEDConfigurator::Private;
	const FIntPoint Resolution = GetDraftWallResolution();
	const int32 Width = GetIntField(CanvasWidth, 0);
	const int32 Height = GetIntField(CanvasHeight, 0);
	const int32 X = GetIntField(CanvasX, 0);
	const int32 Y = GetIntField(CanvasY, 0);
	if (!MappingCheck->IsChecked()) return FText::FromString(TEXT("The full video fills this wall."));
	if (!CabinetPixelOffsets.IsEmpty())
		return DoesScreenFitCanvas() ? FText::FromString(FString::Printf(TEXT("Custom cabinet map   /   %d x %d px input"),Width,Height))
			: FText::FromString(TEXT("Open the pixel map to bring red cabinets inside the input."));
	if (DoesScreenFitCanvas())
	{
		return FText::Format(NSLOCTEXT("TSAVPreVis", "RuntimeLEDCanvasFits", "Screen fits: X {0}-{1}, Y {2}-{3} on the {4} x {5} canvas."),
			FText::AsNumber(X), FText::AsNumber(X + Resolution.X - 1), FText::AsNumber(Y), FText::AsNumber(Y + Resolution.Y - 1),
			FText::AsNumber(Width), FText::AsNumber(Height));
	}
	return FText::Format(NSLOCTEXT("TSAVPreVis", "RuntimeLEDCanvasOverflow", "Screen does not fit: {0} x {1} px at X={2}, Y={3} exceeds the {4} x {5} canvas."),
		FText::AsNumber(Resolution.X), FText::AsNumber(Resolution.Y), FText::AsNumber(X), FText::AsNumber(Y), FText::AsNumber(Width), FText::AsNumber(Height));
}

FTransform UTSAVLEDWallConfiguratorWidget::MakePlacementTransform() const
{
	using namespace TSAVLEDConfigurator::Private;
	const double HalfHeight = LayoutRows * GetFloatField(PanelHeight,50.f) * .5 + GetFloatField(Border,0.f);
	const bool bTowers = SupportCombo->GetSelectedIndex() == 0;
	const bool bHanging = bTowers || SupportCombo->GetSelectedIndex()==2;
	const double FloorZ = HalfHeight + (bHanging ? 100. : 0.);
	// Leave room for the tower feet behind the stage. A ground stack can sit
	// directly on the stage. The legacy and deck-based stage plans share axes.
	FTransform Stage;
	FVector Dimensions;
	if (FTSAVStagePlan::FindLargest(GetWorld(), Stage, Dimensions))
	{
		const FVector Scale = Stage.GetScale3D().GetAbs();
		const double BackEdge = Scale.Y * Dimensions.Y * .5;
		const double Depth = GetFloatField(PanelDepth,12.f);
		const double Width = LayoutColumns * GetFloatField(PanelWidth,50.f) + 2*GetFloatField(Border,0.f);
		const double Span = bTowers ? FMath::Max3(225., Width*.4 + 108.5, Width*.5+25.) : Width*.5+(bHanging?25.:0.);
		const double Yaw = Stage.Rotator().Yaw;
		const FTransform StageFrame(FRotator(0,Yaw,0), Stage.GetLocation());
		const double Z = Scale.Z * Dimensions.Z + HalfHeight + (bHanging ? 50. : 0.);
		const double Upstage = bTowers ? BackEdge + 45. : FMath::Max(0., BackEdge - Depth*.5 - 50.);
		const double Wing = Scale.X * Dimensions.X * .5 + 145. + Span;
		const ATSAVEventScenery* Venue = nullptr;
		bool bDrape = false;
		for (TActorIterator<ATSAVEventScenery> It(GetWorld()); It; ++It)
		{
			if (It->IsHidden()) continue;
			const auto Kind = It->GetSettings().Kind;
			if (Kind == ETSAVEventPiece::Room || Kind == ETSAVEventPiece::Outdoor) Venue = *It;
			if (Kind == ETSAVEventPiece::Backdrop)
			{
				const FVector Offset = StageFrame.InverseTransformPosition(It->GetActorLocation());
				bDrape |= FMath::Abs(Offset.Y - BackEdge) < 100. && FMath::Abs(Offset.X) < Span;
			}
		}
		for (TActorIterator<ATSAVDrape> It(GetWorld()); It; ++It)
		{
			if (It->IsHidden()) continue;
			const FVector Offset=StageFrame.InverseTransformPosition(It->GetActorLocation());
			bDrape |= FMath::Abs(Offset.Y - BackEdge) < 120. &&
				FMath::Abs(Offset.X)<Span+It->GetSpec().Width*FMath::Abs(It->GetActorScale3D().Y)*.5;
		}
		// A wizard backdrop hides a floor-mounted center banner. Prefer a free
		// wing over placing a screen behind that drape or through another wall.
		for (const double X : {0., Wing, -Wing})
		{
			if (X == 0. && bDrape && bTowers) continue;
			const FVector Candidate(X, X == 0. ? Upstage : 0., Z);
			bool bOccupied = false;
			for (TActorIterator<ATSAVLEDWall> It(GetWorld()); It; ++It)
			{
				if (It->IsHidden()) continue;
				const FVector Offset = StageFrame.InverseTransformPosition(It->GetActorLocation()) - Candidate;
				const double OtherWidth = It->GetWallWidthCm()*FMath::Abs(It->GetActorScale3D().Y);
				const double OtherSpan = It->bUseFantekTowers ? FMath::Max3(225., OtherWidth*.4 + 108.5, OtherWidth*.5+25.) : OtherWidth*.5+(It->bFlown?25.:0.);
				if (FMath::Abs(Offset.Y)<205. && FMath::Abs(Offset.X)<Span+OtherSpan+15.) { bOccupied=true; break; }
			}
			if (bOccupied) continue;
			if (Venue)
			{
				const auto& Room = Venue->GetSettings();
				for (const double Side : {-Span, Span})
				{
					const FVector Rear = Candidate + FVector(Side, Depth*.5 + (bTowers ? 150. : 0.), HalfHeight + (bTowers ? 95. : bHanging ? 135. : 0.));
					const FVector Point = Venue->GetActorTransform().InverseTransformPosition(StageFrame.TransformPosition(Rear));
					if (FMath::Abs(Point.X)>Room.Depth*.5 || FMath::Abs(Point.Y)>Room.Width*.5 ||
						(Room.Kind == ETSAVEventPiece::Room && Point.Z > Room.Height)) bOccupied = true;
				}
			}
			if (!bOccupied) return FTransform(FRotator(0,Yaw-90.,0),StageFrame.TransformPosition(Candidate));
		}
	}
	if (const APlayerController* Controller = GetOwningPlayer())
	{
		if (const APlayerCameraManager* Camera = Controller->PlayerCameraManager)
		{
			const FRotator CameraRotation = Camera->GetCameraRotation();
			const FVector Eye = Camera->GetCameraLocation();
			const FVector Look = CameraRotation.Vector();
			const double Distance = Look.Z < -0.1 && Eye.Z > FloorZ ? (FloorZ-Eye.Z)/Look.Z : 800.;
			FVector Position = Eye + Look * Distance;
			Position.Z = FloorZ;
			return FTransform(FRotator(0.0f, CameraRotation.Yaw + 180.0f, 0.0f), Position);
		}
	}
	return FTransform(FRotator::ZeroRotator, FVector(0.0f, 0.0f, FloorZ));
}

void UTSAVLEDWallConfiguratorWidget::UnitsChanged()
{
    using namespace TSAVLEDConfigurator::Private;
    if(bFeetFields==TSAVUnits::Feet())return;
    for(int32 I : {PanelWidth,PanelHeight,PanelDepth,PanelGap,Border,RoundRadius})
    {
        if(!Fields.IsValidIndex(I)||!UnitCaptions.IsValidIndex(I)||!Fields[I]||!UnitCaptions[I])continue;
        const FString Old=Fields[I]->GetText().ToString().TrimStartAndEnd();
        if(Old.IsNumeric())
        {
            const double Native=FCString::Atod(*Old)*Factor(I,bFeetFields);
            Fields[I]->SetText(FText::FromString(TSAVUnits::Number(Native/Factor(I,TSAVUnits::Feet()),8)));
        }
        Fields[I]->SetHintText(FText::FromString(FieldDisplay(Hints[I],I,TSAVUnits::Feet())));
        UnitCaptions[I]->SetText(FText::FromString(UnitsLabel(UnitBaseLabels[I],I)));
    }
    bFeetFields=TSAVUnits::Feet();
    RefreshHeaderControls();
    if(SummaryText)RefreshSummaryAndCanvas();
}

FString UTSAVLEDWallConfiguratorWidget::GetFieldText(const int32 Index) const
{
	return Fields.IsValidIndex(Index) && Fields[Index] ? Fields[Index]->GetText().ToString() : FString();
}

int32 UTSAVLEDWallConfiguratorWidget::GetIntField(const int32 Index, const int32 Fallback) const
{
	const FString Text = GetFieldText(Index).TrimStartAndEnd();
	if (Text.IsEmpty() || Text.Len()>10) return Fallback;
	for (const TCHAR C : Text) if (C < '0' || C > '9') return Fallback;
	const int64 Value = FCString::Atoi64(*Text);
	return Value <= MAX_int32 ? static_cast<int32>(Value) : Fallback;
}

float UTSAVLEDWallConfiguratorWidget::GetFloatField(const int32 Index, const float Fallback) const
{
	const FString Text = GetFieldText(Index).TrimStartAndEnd();
	if (!Text.IsNumeric()) return Fallback;
	const float Value = float(FCString::Atod(*Text)*TSAVLEDConfigurator::Private::Factor(Index,bFeetFields));
	return FMath::IsFinite(Value) ? Value : Fallback;
}

void UTSAVLEDWallConfiguratorWidget::SetFieldText(const int32 Index, const FString& Value)
{
	if (Fields.IsValidIndex(Index) && Fields[Index])
	{
		Fields[Index]->SetText(FText::FromString(TSAVLEDConfigurator::Private::FieldDisplay(Value,Index,bFeetFields)));
	}
}

void UTSAVLEDWallConfiguratorWidget::SetStatus(const FText& Message, const bool bSuccess)
{
	bStatusSuccess = bSuccess;
	if (StatusText)
	{
		StatusText->SetText(Message);
		StatusText->SetColorAndOpacity(bSuccess ? TSAVLEDConfigurator::Private::SuccessColor : TSAVLEDConfigurator::Private::ErrorColor);
	}
}

void UTSAVLEDWallConfiguratorWidget::CloseClicked()
{
	CloseConfigurator();
}

namespace TSAVLEDConfigurator::Private
{
	static FBox CabinetBounds(const ATSAVLEDWall& Wall)
	{
		FTSAVLEDShape Shape;
		Shape.ReadShape(Wall);
		TArray<FVector2D> Trace;
		return ATSAVLEDWall::MeasureWall(Shape, Trace);
	}

	static bool PositionBackdrop(ATSAVBackdropWall& Wall, const FBox& Previous, FString& Error)
	{
		if (Wall.bUseFantekTowers) return true;
		const FBox Next = CabinetBounds(Wall);
		if (!Next.IsValid)
		{
			Error = TEXT("Keep at least one cabinet in the backdrop.");
			return false;
		}
		if (Wall.bFlown) return ATSAVBackdropWall::ValidateHeader(Wall.GetHeaderRig(), float(Next.GetSize().Y), Error);

		// Use the measured rear, center and bottom of the active cabinets. The
		// nominal actor origin can shift on all three axes after a shape edit.
		const auto Anchor = [](const FBox& Box) { return FVector(Box.Min.X, Box.GetCenter().Y, Box.Min.Z); };
		FTransform Pose = Wall.GetActorTransform(), Stage;
		FVector Size;
		const bool bHasStage = FTSAVStagePlan::FindLargest(Wall.GetWorld(), Stage, Size) && Stage.GetScale3D().GetAbs().GetMin() > UE_SMALL_NUMBER;
		const auto OnDeck = [&](const FBox& Bounds)
		{
			if (!bHasStage) return false;
			for (const double X : { Bounds.Min.X, Bounds.Max.X })
				for (const double Y : { Bounds.Min.Y, Bounds.Max.Y })
				{
					const FVector P = Stage.InverseTransformPosition(Pose.TransformPosition(FVector(X, Y, Bounds.Min.Z)));
					if (FMath::Abs(P.X) > Size.X*.5+.05 || FMath::Abs(P.Y) > Size.Y*.5+.05 || FMath::Abs(P.Z-Size.Z) > .05) return false;
				}
			return true;
		};
		// Keep a manually moved wall where the user put it. Only snap to the
		// main stage when the user switches from flown or tower support.
		const bool bCheckDeck = Previous.IsValid ? OnDeck(Previous) : bHasStage;
		if (Previous.IsValid)
			Pose.AddToTranslation(Pose.TransformVector(Anchor(Previous) - Anchor(Next)));
		else if (bHasStage)
		{
			Pose.SetRotation(Stage.GetRotation() * FRotator(0, -90, 0).Quaternion());
			Pose.SetLocation(Stage.TransformPosition(FVector(0, Size.Y*.5, Size.Z)) - Pose.TransformVector(Anchor(Next)));
		}
		if (bCheckDeck && !OnDeck(Next))
		{
			Error = TEXT("The backdrop would extend beyond the stage. Reduce its width or curve, or enlarge the deck.");
			return false;
		}
		Wall.SetActorTransform(Pose, false, nullptr, ETeleportType::TeleportPhysics);
		FVector Shift;
		if (bCheckDeck && (!TSAVPlacement::Fit({&Wall}, Shift) || !Shift.IsNearlyZero()))
		{
			Error = TEXT("The backdrop exceeds the room bounds at this position. Check its size and ceiling clearance.");
			return false;
		}
		return true;
	}
}

void UTSAVLEDWallConfiguratorWidget::ApplyClicked()
{
	if (bBackdrop)
	{
		if (!ReturnBackdrop || !IsValid(ConfiguredWall) || !ValidateDraft(true)) return;
		ApplyFieldsToWall(*ConfiguredWall);
		auto Accept = MoveTemp(ReturnBackdrop);
		Accept(*ConfiguredWall);
		CloseConfigurator();
		return;
	}
	if (!IsValid(ConfiguredWall))
	{
		SetStatus(NSLOCTEXT("TSAVPreVis", "LEDApplyNoWall", "The loaded wall no longer exists. Click Create New Wall."), false);
		return;
	}
	if (!ValidateDraft(true)) return;
	if (const auto* Identity=ConfiguredWall->FindComponentByClass<UTSAVSceneObjectComponent>(); Identity && Identity->bLocked)
	{
		SetStatus(FText::FromString(TEXT("Unlock this wall before updating it, or create a copy.")), false);
		return;
	}
	const FString Before = ConfiguredWall->CaptureTSAVState();
	const FTransform BeforePose = ConfiguredWall->GetActorTransform();
	auto* Backdrop = Cast<ATSAVBackdropWall>(ConfiguredWall.Get());
	const FBox Previous = Backdrop && !Backdrop->bFlown && !Backdrop->bUseFantekTowers
		? TSAVLEDConfigurator::Private::CabinetBounds(*Backdrop) : FBox(ForceInit);
	ApplyFieldsToWall(*ConfiguredWall);
	FString PlacementError;
	if (Backdrop && !TSAVLEDConfigurator::Private::PositionBackdrop(*Backdrop, Previous, PlacementError))
	{
		Backdrop->SetActorTransform(BeforePose, false, nullptr, ETeleportType::TeleportPhysics);
		Backdrop->RestoreTSAVState(Before);
		SetStatus(FText::FromString(PlacementError), false);
		return;
	}
	if (UTSAVCommandSubsystem* Commands = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>() : nullptr)
	{
		const FText Description = NSLOCTEXT("TSAVPreVis", "RuntimeConfigureLEDWallCommand", "Configure LED Wall");
		if (Backdrop && !BeforePose.Equals(Backdrop->GetActorTransform(), 1.e-7))
		{
			// One undo restores both the cabinet layout and its original anchor.
			if (!Commands->CommitAppliedActorStates({Backdrop}, {Before}, Description, {BeforePose}))
				PlacementError = TEXT("The backdrop exceeds the selected room surfaces.");
		}
		else Commands->CommitAppliedActorState(ConfiguredWall, Before, Description, &PlacementError);
		if(!PlacementError.IsEmpty()) { SetStatus(FText::FromString(PlacementError),false); return; }
		const FString DraftName = GetFieldText(TSAVLEDConfigurator::Private::WallName).TrimStartAndEnd();
		if (!DraftName.IsEmpty())
		{
			Commands->SetDisplayName(ConfiguredWall, FText::FromString(DraftName));
		}
	}
	SetStatus(FText::Format(NSLOCTEXT("TSAVPreVis", "LEDApplySuccess", "Updated {0}. Geometry, canvas mapping, and video route are live."),
		TSAVLEDConfigurator::Private::GetObjectDisplayName(ConfiguredWall)), true);
	EditingWallText->SetText(FText::Format(NSLOCTEXT("TSAVPreVis", "LEDEditingWall", "EDITING  {0}"), TSAVLEDConfigurator::Private::GetObjectDisplayName(ConfiguredWall)));
	RebuildPanelGrid();
	RefreshSummaryAndCanvas();
}

#if !UE_BUILD_SHIPPING
bool UTSAVLEDWallConfiguratorWidget::ValidateStageEdits(ATSAVLEDWall* Target, FString& Error)
{
	using namespace TSAVLEDConfigurator::Private;
	const auto Fail = [&Error](const TCHAR* Step) { Error = FString(TEXT("Stage backdrop edit  |  ")) + Step; return false; };
	if (!IsValid(Target) || !Target->IsA<ATSAVBackdropWall>() || Target->bFlown || Target->bUseFantekTowers)
		return Fail(TEXT("expected the generated on-stage backdrop"));
	auto* Editor = CreateWidget<UTSAVLEDWallConfiguratorWidget>(Target->GetWorld()->GetFirstPlayerController());
	if (!Editor) return Fail(TEXT("editor unavailable"));
	Editor->OpenForWall(Target);
	[[maybe_unused]] const auto View = Editor->TakeWidget();
	const auto WorldAnchor = [Target]()
	{
		const FBox Box = CabinetBounds(*Target);
		return Target->GetActorTransform().TransformPosition(FVector(Box.Min.X, Box.GetCenter().Y, Box.Min.Z));
	};
	const FVector InitialAnchor = WorldAnchor();
	const FTransform InitialPose = Target->GetActorTransform();
	const int32 InitialCount = Target->PanelLinks.Num();
	const auto Matches = [&](const FTransform& Pose, int32 Count)
	{
		return Target->GetActorTransform().Equals(Pose, .01) && Target->PanelLinks.Num() == Count &&
			WorldAnchor().Equals(InitialAnchor, .01);
	};

	// Change height, horizontal shape and lateral center in the same edit.
	Editor->SetFieldText(PanelHeight, TEXT("38"));
	Editor->UniformAngle->SetText(FText::FromString(TEXT("5")));
	Editor->BendPanelsClicked();
	Editor->BeginPanelDrag(FIntPoint(0,0), false, false);
	Editor->UpdatePanelDrag(FIntPoint(0,Target->Rows-1));
	Editor->FinishPanelDrag(false);
	Editor->SetSelectedStyle(ETSAVLEDPanelEdgeStyle::Disabled);
	Editor->ApplyClicked();
	if (!Editor->bStatusSuccess) return Fail(*Editor->StatusText->GetText().ToString());
	const FTransform EditedPose = Target->GetActorTransform();
	const int32 EditedCount = InitialCount - Target->Rows;
	if (InitialPose.Equals(EditedPose, .01) || !Matches(EditedPose, EditedCount))
		return Fail(TEXT("anchor after curve, height change and blanking"));
	Editor->UndoClicked();
	if (!Matches(InitialPose, InitialCount)) return Fail(TEXT("single-step undo"));
	Editor->RedoClicked();
	if (!Matches(EditedPose, EditedCount)) return Fail(TEXT("single-step redo"));
	Editor->SetFieldText(PanelWidth, TEXT("180"));
	Editor->ApplyClicked();
	if (Editor->bStatusSuccess || !Matches(EditedPose, EditedCount)) return Fail(TEXT("oversize wall rollback"));
	Editor->UndoClicked();
	if (!Matches(InitialPose, InitialCount)) return Fail(TEXT("history after rollback"));
	Editor->SupportCombo->SetSelectedIndex(2);
	Editor->HeaderDraft.Picks=3;
	Editor->HeaderDraft.EndInsetPercent=14;
	Editor->HeaderDraft.bBlack=false;
	Editor->ApplyClicked();
	const auto* StageWall=CastChecked<ATSAVBackdropWall>(Target);
	if (!Editor->bStatusSuccess || !Target->bFlown || StageWall->GetHeaderRig().Picks!=3 ||
		StageWall->GetHeaderRig().EndInsetPercent!=14 || StageWall->GetHeaderRig().bBlack)
		return Fail(TEXT("post-build flown support edit"));
	Editor->UndoClicked();
	if (Target->bFlown || !Matches(InitialPose,InitialCount)) return Fail(TEXT("undo flown support edit"));
	UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_BACKDROP_ANCHOR_PASS curve=1 blanking=1 undo=1 redo=1 overhang=1"));
	return true;
}
#endif

void UTSAVLEDWallConfiguratorWidget::CreateNewClicked()
{
	if (bBackdrop) return;
	if (!ValidateDraft(true)) return;
	UTSAVCommandSubsystem* Commands = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;
	if (!Commands || !GetWorld())
	{
		SetStatus(NSLOCTEXT("TSAVPreVis", "LEDCreateNoWorld", "The runtime world is not ready to create an LED wall."), false);
		return;
	}
	const FString DraftName = GetFieldText(TSAVLEDConfigurator::Private::WallName).TrimStartAndEnd();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FTransform Transform = MakePlacementTransform();
	if (IsValid(ConfiguredWall))
	{
		Transform = ConfiguredWall->GetActorTransform();
		const double NewWidth = LayoutColumns*GetFloatField(TSAVLEDConfigurator::Private::PanelWidth,50.f) + 2*GetFloatField(TSAVLEDConfigurator::Private::Border,0.f);
		const double Scale = FMath::Abs(Transform.GetScale3D().Y);
		auto LateralExtent = [Scale](double Width, bool bTowers)
		{
			Width *= Scale;
			return bTowers ? FMath::Max3(225., Width * .4 + 108.5, Width * .5+25.) : Width * .5+25.;
		};
		const double Offset = LateralExtent(ConfiguredWall->GetWallWidthCm(), ConfiguredWall->bUseFantekTowers)
			+ LateralExtent(NewWidth, SupportCombo->GetSelectedIndex() == 0) + 25.;
		Transform.AddToTranslation(ConfiguredWall->GetActorRightVector() * Offset);
	}
	ATSAVLEDWall* NewWall = GetWorld()->SpawnActor<ATSAVLEDWall>(ATSAVLEDWall::StaticClass(), Transform, Params);
	auto* Identity = UTSAVSceneObjectComponent::EnsureForActor(NewWall);
	if (!Identity)
	{
		if (NewWall) NewWall->Destroy();
		SetStatus(FText::FromString(TEXT("Could not add the LED wall.")), false);
		return;
	}
	Identity->DisplayName = FText::FromString((DraftName.IsEmpty() ? FString(TEXT("LED Wall")) : DraftName) +
		(IsValid(ConfiguredWall) && DraftName==TSAVLEDConfigurator::Private::GetObjectDisplayName(ConfiguredWall).ToString() ? TEXT(" copy") : TEXT("")));
	Identity->ObjectType = ETSAVObjectType::LED;
	ApplyFieldsToWall(*NewWall);
	if (!Commands->CommitSpawnedActor(NewWall, FText::FromString(TEXT("Add LED wall"))))
	{
		NewWall->Destroy();
		SetStatus(FText::FromString(TEXT("The LED wall and supports exceed the selected room bounds.")), false);
		return;
	}
	ConfiguredWall = NewWall;
	LoadFromWall();
	if (ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
	{
		LocalPlayer->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActor(NewWall);
	}
	EditingWallText->SetText(FText::Format(NSLOCTEXT("TSAVPreVis", "LEDEditingWall", "EDITING  {0}"), TSAVLEDConfigurator::Private::GetObjectDisplayName(NewWall)));
	SetStatus(FText::Format(NSLOCTEXT("TSAVPreVis", "LEDCreateSuccess", "Created {0}."), TSAVLEDConfigurator::Private::GetObjectDisplayName(NewWall)), true);
	RefreshSummaryAndCanvas();
}

void UTSAVLEDWallConfiguratorWidget::UndoClicked()
{
	if (bBackdrop) return;
	if (UTSAVCommandSubsystem* Commands = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>() : nullptr)
	{
		Commands->Undo();
	}
	ReloadAfterHistory();
}

void UTSAVLEDWallConfiguratorWidget::RedoClicked()
{
	if (bBackdrop) return;
	if (UTSAVCommandSubsystem* Commands = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>() : nullptr)
	{
		Commands->Redo();
	}
	ReloadAfterHistory();
}

void UTSAVLEDWallConfiguratorWidget::ReloadAfterHistory()
{
	const FGuid PreviousId = ConfiguredId;
	if (!IsValid(ConfiguredWall) && PreviousId.IsValid() && GetWorld())
	{
		ConfiguredWall = nullptr;
		for (TActorIterator<ATSAVLEDWall> It(GetWorld()); It; ++It)
		{
			const auto* Identity = It->FindComponentByClass<UTSAVSceneObjectComponent>();
			if (Identity && Identity->ObjectId == PreviousId) { ConfiguredWall=*It; break; }
		}
	}
	LoadFromWall();
	if (!IsValid(ConfiguredWall)) ConfiguredId=PreviousId;
}

void UTSAVLEDWallConfiguratorWidget::RefreshPreviewClicked()
{
	if (!ValidateDraft(false)) return;
	RebuildPanelGrid();
	if (!DoesScreenFitCanvas()) { SetStatus(GetCanvasStatus(), false); return; }
	SetStatus(FText::FromString(bBackdrop ? TEXT("Draft ready. Choose Use backdrop to return to event setup.") :
		IsValid(ConfiguredWall) ? TEXT("Draft ready. Update wall to keep these changes.") : TEXT("Draft ready. Create wall to place it in the event.")), true);
}

void UTSAVLEDWallConfiguratorWidget::SelectAllClicked()
{
	if (!CommitPanelFields()) return;
	SelectionAnchor = FIntPoint::ZeroValue;
	PanelSelection.Init(true, LayoutColumns * LayoutRows);
	RebuildPanelGrid();
	RefreshPanelFields();
	RefreshCurvePreview();
}

void UTSAVLEDWallConfiguratorWidget::ClearSelectionClicked()
{
	if (!CommitPanelFields()) return;
	SelectionAnchor = FIntPoint::NoneValue;
	PanelSelection.Init(false, LayoutColumns * LayoutRows);
	RebuildPanelGrid();
	RefreshPanelFields();
	RefreshCurvePreview();
}

void UTSAVLEDWallConfiguratorWidget::ApplyStyleClicked()
{
	SetSelectedStyle(SelectedPanelStyle);
}

void UTSAVLEDWallConfiguratorWidget::ResetStyleClicked()
{
	SetSelectedStyle(ETSAVLEDPanelEdgeStyle::Square);
}

void UTSAVLEDWallConfiguratorWidget::BlankClicked()
{
	SetSelectedStyle(ETSAVLEDPanelEdgeStyle::Disabled);
}

void UTSAVLEDWallConfiguratorWidget::RestoreClicked()
{
	SetSelectedStyle(ETSAVLEDPanelEdgeStyle::Square, true);
}

void UTSAVLEDWallConfiguratorWidget::SetSelectedStyle(ETSAVLEDPanelEdgeStyle Style, bool bRestore)
{
	if (!PanelSelection.Contains(true))
	{
		SetStatus(NSLOCTEXT("TSAVPreVis", "LEDNoCabinetSelection", "Select one or more cabinets in the grid first."), false);
		return;
	}
	for (int32 Index = 0; Index < PanelEdgeStyles.Num(); ++Index)
	{
		if (PanelSelection.IsValidIndex(Index) && PanelSelection[Index])
		{
			auto& Current = PanelEdgeStyles[Index];
			if (bRestore)
			{
				if (Current != ETSAVLEDPanelEdgeStyle::Disabled) continue;
				Current = StylesBeforeBlank.FindRef(Index);
			}
			else
			{
				if (Style == Current) continue;
				if (Style == ETSAVLEDPanelEdgeStyle::Disabled && Current != ETSAVLEDPanelEdgeStyle::Square)
					StylesBeforeBlank.Add(Index, Current);
				Current = Style;
			}
			if (Current != ETSAVLEDPanelEdgeStyle::Disabled) StylesBeforeBlank.Remove(Index);
		}
	}
	RebuildPanelGrid();
	RefreshSummaryAndCanvas();
	SetStatus(bBackdrop ? FText::FromString(TEXT("Shapes updated. Choose Use backdrop to keep them.")) :
		NSLOCTEXT("TSAVPreVis", "LEDShapeStaged", "Cabinet shapes staged. Create or update the wall to keep the change."), true);
}

void UTSAVLEDWallConfiguratorWidget::RefreshPanelFields()
{
	using namespace TSAVLEDConfigurator::Private;
	if (!PanelAngleTools || PanelFields.Num() != PanelAngleCount) return;
	FTSAVLEDShape Shape;
	ReadShape(Shape);
	float First[PanelAngleCount] = {};
	bool bHasSelection = false;
	bool Mixed[PanelAngleCount] = {};
	for (int32 Index = 0; Index < PanelSelection.Num(); ++Index)
	{
		if (!PanelSelection[Index]) continue;
		const auto Bend = Shape.GetEffectiveBend(Index % LayoutColumns, Index / LayoutColumns);
		for (int32 I = 0; I < PanelFields.Num(); ++I)
		{
			const float Value = I == PanelCurveTotal ? Bend.CurveA + Bend.CurveB : Bend.*BendMembers[I];
			if (!bHasSelection) First[I] = Value;
			else if (First[I] != Value) Mixed[I] = true;
		}
		bHasSelection = true;
	}
	PanelAngleTools->SetIsEnabled(bHasSelection);
	LoadedPanelValues.SetNum(PanelFields.Num());
	for (int32 I = 0; I < PanelFields.Num(); ++I)
	{
		LoadedPanelValues[I] = bHasSelection && !Mixed[I] ? FString::SanitizeFloat(First[I], 0) : FString();
		PanelFields[I]->SetHintText(FText::FromString(Mixed[I] ? TEXT("Mixed") : TEXT("-")));
		PanelFields[I]->SetText(FText::FromString(LoadedPanelValues[I]));
	}
}

void UTSAVLEDWallConfiguratorWidget::PanelAnglesCommitted(const FText&, ETextCommit::Type How)
{
	if (How == ETextCommit::OnEnter) ApplyPanelAnglesClicked();
}

void UTSAVLEDWallConfiguratorWidget::SplitCurveChanged(bool bSplit)
{
	using namespace TSAVLEDConfigurator::Private;
	// Save the visible form before exposing its alternate representation.
	if (!CommitPanelFields())
	{
		SplitCurveCheck->SetIsChecked(!bSplit);
		return;
	}
	RefreshPanelFields();
	for (int32 I : { PanelCurveA, PanelCurveB, PanelCurveTotal })
	{
		const bool bVisible = I == PanelCurveTotal ? !bSplit : bSplit;
		PanelFields[I]->GetParent()->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}

void UTSAVLEDWallConfiguratorWidget::ApplyPanelAnglesClicked()
{
	if (!CommitPanelFields()) return;
	RefreshPanelFields();
	SetStatus(FText::FromString(TEXT("Selection angles set in this draft. Choose Use wall angles to remove custom angles.")), true);
}

bool UTSAVLEDWallConfiguratorWidget::CommitPanelFields()
{
	using namespace TSAVLEDConfigurator::Private;
	if (PanelFields.Num() != LoadedPanelValues.Num() || !PanelSelection.Contains(true)) return true;
	// Only write edited values. Mixed fields and untouched inherited curves
	// can differ on every cabinet, even across a single selection.
	TOptional<TSAVCalc::FExpression> Changed[PanelAngleCount];
	bool bEdited = false;
	for (int32 I = 0; I < PanelFields.Num(); ++I)
	{
		const FString Value = PanelFields[I]->GetText().ToString().TrimStartAndEnd();
		if (Value.IsEmpty() || Value == LoadedPanelValues[I]) continue;
		TSAVCalc::FExpression Formula;
		if (!TSAVCalc::Parse(Value,Formula))
		{
			SetStatus(FText::FromString(TEXT("Check the cabinet angle calculation.")), false);
			return false;
		}
		Changed[I] = Formula;
		bEdited = true;
	}
	if (!bEdited) return true;
	FTSAVLEDShape Shape;
	ReadShape(Shape);
	// Validate every selected cabinet before touching the draft.
	auto Updated = PanelBends;
	for (int32 Index = 0; Index < PanelSelection.Num(); ++Index)
	{
		if (!PanelSelection[Index]) continue;
		auto Bend = Shape.GetEffectiveBend(Index % LayoutColumns, Index / LayoutColumns);
		Bend.bEnabled = true;
		for (int32 I = 0; I < PanelAngleCount; ++I)
		{
			if (!Changed[I].IsSet()) continue;
			const bool bTotal = I == PanelCurveTotal;
			const int32 Limit = bTotal ? 180 : 90;
			const double Start = bTotal ? Bend.CurveA + Bend.CurveB : Bend.*BendMembers[I];
			const double Angle = Changed[I]->Apply(Start);
			if (!FMath::IsFinite(Angle) || FMath::Abs(Angle) > Limit || !FMath::IsNearlyEqual(Angle, FMath::GridSnap(Angle, .5)))
			{
				SetStatus(FText::FromString(FString::Printf(TEXT("%s needs an angle from -%d to %d in 0.5 degree steps."), BendLabels[I], Limit, Limit)), false);
				return false;
			}
			if (bTotal)
			{
				Bend.CurveA = FMath::GridSnap(float(Angle)*.5f,.5f);
				Bend.CurveB = float(Angle) - Bend.CurveA;
			}
			else Bend.*BendMembers[I] = float(Angle);
		}
		Updated[Index] = Bend;
	}
	PanelBends = MoveTemp(Updated);
	RefreshPanelFields();
	RebuildPanelGrid();
	RefreshSummaryAndCanvas();
	return true;
}

void UTSAVLEDWallConfiguratorWidget::ResetPanelAnglesClicked()
{
	for (int32 Index = 0; Index < PanelSelection.Num(); ++Index)
		if (PanelSelection[Index]) PanelBends[Index] = FTSAVLEDPanelBend();
	RefreshPanelFields();
	RebuildPanelGrid();
	RefreshSummaryAndCanvas();
	SetStatus(FText::FromString(TEXT("Selection follows the wall's seam and curve settings.")), true);
}

void UTSAVLEDWallConfiguratorWidget::HandlePanelCellClicked(const int32 Column, const int32 Row)
{
	const int32 Index = Row * LayoutColumns + Column;
	if (PanelSelection.IsValidIndex(Index) && CommitPanelFields())
	{
		SelectionAnchor = FIntPoint(Column, Row);
		PanelSelection[Index] = !PanelSelection[Index];
		RebuildPanelGrid();
		RefreshPanelFields();
		RefreshCurvePreview();
	}
}

void UTSAVLEDWallConfiguratorWidget::PanelPresetChanged(const FString SelectedItem, const ESelectInfo::Type SelectionType)
{
	using namespace TSAVLEDConfigurator::Private;
	if (!PanelPresetCombo || SelectionType == ESelectInfo::Direct)
	{
		return;
	}
	UpdateControls();
	const int32 Index = PanelPresetCombo->GetSelectedIndex() - 1;
	if (!AvailablePanelDefinitions.IsValidIndex(Index))
	{
		return;
	}
	const UTSAVLEDPanelDefinition* Definition = AvailablePanelDefinitions[Index];
	SetFieldText(PanelWidth, FString::SanitizeFloat(FMath::Max(Definition->WidthCm,10.f)));
	SetFieldText(PanelHeight, FString::SanitizeFloat(FMath::Max(Definition->HeightCm,10.f)));
	SetFieldText(PanelDepth, FString::SanitizeFloat(FMath::Max(Definition->DepthCm,1.f)));
	SetFieldText(Border, FString::SanitizeFloat(Definition->BezelCm));
	SetFieldText(PanelResolutionX, FString::FromInt(Definition->ResolutionX));
	SetFieldText(PanelResolutionY, FString::FromInt(Definition->ResolutionY));
	SetFieldText(CabinetWatts, FString::SanitizeFloat(Definition->PanelWatts));
	SetFieldText(PowerFactor, FString::SanitizeFloat(Definition->PanelPowerFactor));
	SetFieldText(SupplyVolts, FString::SanitizeFloat(Definition->CircuitVolts));
	SetFieldText(CircuitCountLimit, FString::FromInt(Definition->PanelsPerCircuit));
	ConfirmPowerCheck->SetIsChecked(Definition->bPanelPowerConfirmed);
	RebuildPanelGrid();
	RefreshSummaryAndCanvas();
}

void UTSAVLEDWallConfiguratorWidget::PanelStyleChanged(const FString SelectedItem, const ESelectInfo::Type SelectionType)
{
	if (PanelStyleCombo)
	{
		SelectedPanelStyle = static_cast<ETSAVLEDPanelEdgeStyle>(FMath::Clamp(PanelStyleCombo->GetSelectedIndex(), 0, static_cast<int32>(ETSAVLEDPanelEdgeStyle::Disabled)));
	}
}

#if !UE_BUILD_SHIPPING
bool UTSAVLEDWallConfiguratorWidget::ValidateBackdropWorkflow()
{
	using namespace TSAVLEDConfigurator::Private;
	auto* Commands = GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	const FText UndoBefore = Commands->GetUndoDescription();
	const FText RedoBefore = Commands->GetRedoDescription();
	auto Fail = [](const TCHAR* Step)
	{
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_BACKDROP_EDITOR_FAIL %s"),Step);
		return false;
	};
	FTSAVBackdropSpec Input, Result;
	Input.bEnabled = true;
	Input.BottomCm = 15;
	Input.SetbackCm = 25;
	Input.Output = TEXT("Aux 2");
	int32 Accepted = 0;
	auto Accept = [&](const FTSAVBackdropSpec& Draft) { Result = Draft; ++Accepted; };
	auto* Editor = CreateBackdropEditor(GetOwningPlayer(), Input, Accept);
	if (!Editor || !Editor->ConfiguredWall || !Editor->ConfiguredWall->IsHidden() ||
		Editor->ConfiguredWall->FindComponentByClass<UTSAVSceneObjectComponent>() ||
		Editor->GetPanelCellCount()!=Input.Columns*Input.Rows) return Fail(TEXT("isolated draft and initial cabinet count"));
	TWeakObjectPtr<ATSAVLEDWall> Scratch = Editor->ConfiguredWall.Get();
	Editor->CreateNewClicked();
	Editor->UndoClicked();
	Editor->RedoClicked();
	Editor->WideClicked();
	Editor->UniformAngle->SetText(FText::FromString(TEXT("2.5")));
	Editor->BendPanelsClicked();
	Editor->BendRowsClicked();
	Editor->HandlePanelCellClicked(2, 1);
	Editor->SelectedPanelStyle = ETSAVLEDPanelEdgeStyle::RoundTopLeft;
	Editor->ApplyStyleClicked();
	if (Editor->SupportCombo->GetSelectedIndex() != 1 || Editor->SupportCombo->GetSelectedOption() != TEXT("On stage"))
		return Fail(TEXT("default deck support"));
	Editor->SupportCombo->SetSelectedIndex(2);
	Editor->HeaderDraft.Picks=4;
	Editor->HeaderDraft.EndInsetPercent=15;
	Editor->HeaderDraft.bBlack=false;
	Editor->RefreshSummaryAndCanvas();
	if (Editor->HeaderControls->GetVisibility()!=ESlateVisibility::Visible || Editor->HeaderWidthCm<=0)
		return Fail(TEXT("flown support control visibility and span"));
	auto Drag = [Editor](FIntPoint Start, FIntPoint End, bool bShift = false, bool bCtrl = false)
	{
		Editor->BeginPanelDrag(Start, bShift, bCtrl);
		Editor->UpdatePanelDrag(End);
		Editor->FinishPanelDrag(false);
	};
	Editor->BeginPanelDrag({2, 1}, false, false);
	Editor->UpdatePanelDrag({5, 3});
	Editor->UpdatePanelDrag({3, 2});
	Editor->FinishPanelDrag(false);
	if (!Editor->PanelSelection[18] || !Editor->PanelSelection[35] || Editor->PanelSelection[20] || Editor->PanelSelection[53])
		return Fail(TEXT("shrinking a selection"));
	Drag({4, 2}, {4, 2}, true);
	if (!Editor->PanelSelection[20] || !Editor->PanelSelection[36]) return Fail(TEXT("extend from anchor"));
	Drag({3, 2}, {4, 1}, false, true);
	const auto Picked = Editor->PanelSelection;
	if (!Picked[18] || !Picked[34] || Picked[19] || Picked[20] || Picked[35] || Picked[36])
		return Fail(TEXT("reverse rectangle toggle"));
	Editor->BeginPanelDrag({0, 0}, false, false);
	Editor->FinishPanelDrag(true);
	if (Picked != Editor->PanelSelection) return Fail(TEXT("cancel a drag"));
	Editor->PanelFields[PanelYaw]->SetText(FText::FromString(TEXT("2+3")));
	Editor->PanelFields[PanelPitch]->SetText(FText::FromString(TEXT("-2")));
	Editor->PanelFields[PanelCurveTotal]->SetText(FText::FromString(TEXT("4.25")));
	if (Editor->CommitPanelFields() || Editor->PanelBends[18].bEnabled)
		return Fail(TEXT("reject fractional cabinet angle atomically"));
	Editor->PanelFields[PanelCurveTotal]->SetText(FText::FromString(TEXT("-5.5")));
	Editor->SplitCurveCheck->SetIsChecked(true);
	Editor->SplitCurveChanged(true);
	const auto& Split = Editor->PanelBends[18];
	if (Split.CurveA + Split.CurveB != -5.5f || FMath::Abs(Split.CurveA - Split.CurveB) != .5f)
		return Fail(TEXT("split odd total in half-degree steps"));
	Editor->PanelFields[PanelCurveA]->SetText(FText::FromString(TEXT("1")));
	Editor->PanelFields[PanelCurveB]->SetText(FText::FromString(TEXT("4")));
	Editor->ApplyPanelAnglesClicked();
	Editor->SplitCurveCheck->SetIsChecked(false);
	Editor->SplitCurveChanged(false);
	if (FCString::Atof(*Editor->PanelFields[PanelCurveTotal]->GetText().ToString()) != 5.f)
		return Fail(TEXT("show split curve total"));
	Editor->BlankClicked();
	Editor->BlankClicked();
	Editor->RestoreClicked();
	if (Editor->PanelEdgeStyles[18] != ETSAVLEDPanelEdgeStyle::RoundTopLeft ||
		Editor->PanelEdgeStyles[34] != ETSAVLEDPanelEdgeStyle::Square || Editor->PanelBends[34].Pitch != -2)
		return Fail(TEXT("restore shaped cabinet and angles"));
	Drag({3, 1}, {3, 1}, false, true);
	if (!Editor->PanelFields[PanelPitch]->GetText().IsEmpty() || !Editor->PanelFields[PanelCurveTotal]->GetText().IsEmpty())
		return Fail(TEXT("mixed cabinet selection"));
	Editor->PanelFields[PanelYaw]->SetText(FText::FromString(TEXT("6")));
	Editor->ApplyPanelAnglesClicked();
	if (Editor->PanelBends[18].Pitch != -2 || Editor->PanelBends[19].Pitch != 0 ||
		Editor->PanelBends[19].CurveA + Editor->PanelBends[19].CurveB != 2.5f)
		return Fail(TEXT("preserve untouched mixed and inherited angles"));
	Drag({3, 1}, {3, 1});
	Editor->ResetPanelAnglesClicked();
	Editor->SetSelectedStyle(ETSAVLEDPanelEdgeStyle::RoundBottomRight);
	Editor->BlankClicked();
	Editor->SetGridPreset(17, 9);
	if (!Editor->PanelSelection[20] || Editor->PanelEdgeStyles[20] != ETSAVLEDPanelEdgeStyle::Disabled ||
		Editor->StylesBeforeBlank.Num()!=1 || Editor->StylesBeforeBlank.FindRef(20)!=ETSAVLEDPanelEdgeStyle::RoundBottomRight ||
		Editor->PanelBends[20].bEnabled || Editor->PanelBends[36].Yaw != 6)
		return Fail(TEXT("remap selection, holes and angles by coordinates"));
	Editor->WideClicked();
	Editor->SetFieldText(FlatRows, TEXT("3"));
	Editor->SetFieldText(ColumnSeams, TEXT("0.2"));
	Editor->ApplyClicked();
	if (Accepted || Editor->bStatusSuccess) return Fail(TEXT("invalid seam step"));
	Editor->SetFieldText(ColumnSeams,TEXT("0, -5, 0"));
	auto Patch=Editor->PixelDraft();
	Patch.CabinetDataLinks.Init(FIntPoint::ZeroValue,144);
	Patch.CabinetDataLinks[16]=FIntPoint(3,1);
	Patch.CabinetDataLinks[17]=FIntPoint(3,2);
	Editor->StagePixelMap(Patch);
	Editor->ApplyClicked();
	if (Scratch.IsValid() || Editor->IsInViewport() || Accepted!=1 || !Result.bEnabled || Result.BottomCm!=15 ||
		Result.SetbackCm!=25 || Result.Output!=TEXT("Aux 2") || Result.Columns!=16 || Result.Rows!=9 ||
		Result.bUseCanvasMapping || Result.CanvasResolution!=Result.Resolution() || Result.CabinetDataLinks!=Patch.CabinetDataLinks ||
		Result.PanelEdgeStyles.Num()!=144 || Result.PanelEdgeStyles[18]!=ETSAVLEDPanelEdgeStyle::RoundTopLeft ||
		!Result.bFlown || Result.bUseFantekTowers || Result.PanelEdgeStyles[19]!=ETSAVLEDPanelEdgeStyle::Disabled ||
		Result.HeaderRig.Picks!=4 || Result.HeaderRig.EndInsetPercent!=15 || Result.HeaderRig.bBlack ||
		Result.StylesBeforeBlank.Num()!=1 || Result.StylesBeforeBlank.FindRef(19)!=ETSAVLEDPanelEdgeStyle::RoundBottomRight ||
		Result.PanelBends.Num()!=144 || !Result.PanelBends[18].bEnabled || Result.PanelBends[18].Yaw!=6 ||
		Result.PanelBends[18].Pitch!=-2 || Result.PanelBends[34].CurveA!=1 || Result.PanelBends[34].CurveB!=4 ||
		Result.ColumnSeamAnglesDegrees.Num()!=15 || Result.ColumnSeamAnglesDegrees[1]!=-5.f ||
		Result.RowSeamAnglesDegrees.Num()!=8 || Result.RowSeamAnglesDegrees.Last()!=2.5f ||
		Result.ColumnInternalCurveEnabled.Num()!=16 || Result.ColumnInternalCurveEnabled.Contains(false) ||
		Result.ColumnInternalCurveAngleADegrees.Last()+Result.ColumnInternalCurveAngleBDegrees.Last()!=2.5f ||
		Result.RowIgnoreInternalColumnCurves.Num()!=9 || !Result.RowIgnoreInternalColumnCurves[2])
		return Fail(TEXT("accept, curves, shape, mapped pixels or cleanup"));
	Result.bUseCanvasMapping = true;
	Result.CanvasResolution = FIntPoint(4096,2160);
	Result.CanvasPosition = FIntPoint(100,100);
	Editor = CreateBackdropEditor(GetOwningPlayer(), Result, Accept);
	if (!Editor || !Editor->MappingCheck->IsChecked() || Editor->GetIntField(CanvasX,0)!=100 ||
		Editor->CabinetDataLinks!=Patch.CabinetDataLinks ||
		Editor->SupportCombo->GetSelectedIndex()!=2 || Editor->PanelBends[18].Yaw!=6 ||
		Editor->HeaderDraft.Picks!=4 || Editor->HeaderDraft.EndInsetPercent!=15 || Editor->HeaderDraft.bBlack ||
		Editor->PanelEdgeStyles[19]!=ETSAVLEDPanelEdgeStyle::Disabled)
		return Fail(TEXT("reopening a mapped processor canvas"));
	Scratch = Editor->ConfiguredWall.Get();
	Patch=Editor->PixelDraft();
	Patch.CabinetPixelOffsets.Reset();
	for (int32 I=0;I<144;++I) Patch.CabinetPixelOffsets.Emplace(I%16*Patch.PanelResolutionX,I/16*Patch.PanelResolutionY);
	Swap(Patch.CabinetPixelOffsets[1],Patch.CabinetPixelOffsets[2]);
	Editor->StagePixelMap(Patch);
	const auto Reopened=Editor->PixelDraft();
	if (Reopened.CabinetPixelOffsets!=Patch.CabinetPixelOffsets || Reopened.CabinetDataLinks!=Patch.CabinetDataLinks ||
		!Reopened.bUseCanvasMapping || Reopened.CanvasPosition!=Patch.CanvasPosition || Reopened.CanvasResolution!=Patch.CanvasResolution)
		return Fail(TEXT("staging pixel offsets and ports together"));
	// This path reopens an accepted startup draft without an actor JSON round trip.
	Editor->HandlePanelCellClicked(3, 1);
	Editor->RestoreClicked();
	if (Editor->PanelEdgeStyles[19]!=ETSAVLEDPanelEdgeStyle::RoundBottomRight || !Editor->StylesBeforeBlank.IsEmpty())
		return Fail(TEXT("restore rounded cut after reopening the backdrop editor"));
	Editor->FlattenClicked();
	Editor->CloseConfigurator();
	if (Scratch.IsValid() || Accepted!=1 || !Result.CabinetPixelOffsets.IsEmpty() || Result.CabinetDataLinks!=Patch.CabinetDataLinks ||
		!UndoBefore.EqualTo(Commands->GetUndoDescription()) ||
		!RedoBefore.EqualTo(Commands->GetRedoDescription())) return Fail(TEXT("cancel and command history"));
	UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_LED_PANEL_EDIT_PASS"));
	return true;
}

bool UTSAVLEDWallConfiguratorWidget::ValidateDraftWorkflow()
{
	using namespace TSAVLEDConfigurator::Private;
	ATSAVLEDWall* Original = ConfiguredWall.Get();
	if (!IsValid(Original)) return false;
	const FString Before = Original->CaptureTSAVState();
	auto Fail = [](const TCHAR* Step)
	{
		UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("LED draft validation failed at %s"), Step);
		return false;
	};

	if (!ValidateBackdropWorkflow() || Original->CaptureTSAVState()!=Before) return Fail(TEXT("isolated stage backdrop editor"));
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_BACKDROP_EDITOR_PASS geometry=1 curves=1 canvas=1 isolated=1 cancel=1"));
    const bool InitialFeet=TSAVUnits::Feet();
    // Use a non-standard draft to catch lost inputs and double conversion on a live change.
    SetFieldText(PanelWidth,TEXT("62.5"));
    SetFieldText(RoundRadius,TEXT("1.55"));
    for(bool Imperial : {!InitialFeet,InitialFeet})
    {
        TSAVUnits::SetFeet(Imperial);
        const double Shown=FCString::Atod(*GetFieldText(PanelWidth));
        if(!FMath::IsNearlyEqual(Shown,Imperial?62.5/2.54:62.5,.00001)||
           !FMath::IsNearlyEqual(GetFloatField(PanelWidth,0),62.5f,.0001f)||
           !FMath::IsNearlyEqual(GetFloatField(RoundRadius,0),1.55f,.00001f)||
           !UnitCaptions[PanelWidth]->GetText().ToString().Contains(Imperial?TEXT("(in)"):TEXT("(cm)"))||
           !FMath::IsNearlyEqual(TSAVUnits::ToKg(TSAVUnits::ToWeight(187.5)),187.5,.000001)||
           Original->CaptureTSAVState()!=Before) return Fail(TEXT("Live app unit conversion"));
    }
    UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_GLOBAL_UNITS_PASS LED draft, radius, mass, labels and unchanged wall"));
	OpenForWall(nullptr);
	WideClicked();
	if (ConfiguredWall || GetPanelCellCount() != 144 || !MappingCheck->IsChecked()) return Fail(TEXT("new pixel-mapped draft"));
	BannerClicked();
	if (GetPanelCellCount() != 36) return Fail(TEXT("banner preset"));
	SetFieldText(Columns,TEXT("6abc"));
	CreateNewClicked();
	if (bStatusSuccess || ConfiguredWall) return Fail(TEXT("invalid column rejection"));
	StandardClicked();
	SetFieldText(PanelResolutionX,TEXT("128"));
	SetFieldText(PanelResolutionY,TEXT("128"));
	FitCanvasClicked();
	if (!MappingCheck->IsChecked() || !DoesScreenFitCanvas() || GetIntField(CanvasWidth,0)!=1024 ||
		GetIntField(CanvasHeight,0)!=512) return Fail(TEXT("fit processor canvas"));
	SetFieldText(CanvasX,TEXT("1"));
	CreateNewClicked();
	if (bStatusSuccess || ConfiguredWall) return Fail(TEXT("canvas overflow rejection"));
	SetFieldText(CanvasX,TEXT("0"));
	SetFieldText(PowerFactor,TEXT("0"));
	if (ValidateDraft(true)) return Fail(TEXT("reject zero power factor"));
	SetFieldText(PowerFactor,TEXT("0.9"));
	SetFieldText(CircuitCountLimit,TEXT("1.5"));
	if (ValidateDraft(true)) return Fail(TEXT("reject fractional circuit grouping"));
	SetFieldText(CircuitCountLimit,TEXT("7"));
	SetFieldText(CabinetWatts,TEXT("315"));
	SetFieldText(SupplyVolts,TEXT("208"));
	ConfirmPowerCheck->SetIsChecked(true);
	CircuitViewCheck->SetIsChecked(true);
	SupportCombo->SetSelectedIndex(0);
	LinkPatternCombo->SetSelectedIndex(1);
	HandlePanelCellClicked(0,0);
	SetSelectedStyle(ETSAVLEDPanelEdgeStyle::DiagonalBottomLeft);
	SelectedPanelStyle = ETSAVLEDPanelEdgeStyle::Disabled;
	ApplyStyleClicked();
	CreateNewClicked();
	if (!IsValid(ConfiguredWall) || ConfiguredWall == Original || ConfiguredWall->PanelLinks.Num()!=31 ||
		ConfiguredWall->PanelLinks[7].GridPosition != FIntPoint(7,1) || ConfiguredWall->PanelLinks[7].LinkIndex!=8)
		return Fail(TEXT("serpentine link order with empty slot"));
	auto HasPower = [](ATSAVLEDWall* Wall)
	{
		return Wall->bUseFantekTowers && Wall->bPanelPowerConfirmed && Wall->PanelWatts == 315.f &&
			Wall->PanelPowerFactor == .9f && Wall->CircuitVolts == 208.f && Wall->PanelsPerCircuit == 7 &&
			Wall->PanelLinks.Num() == 31 && Wall->PanelLinks[6].CircuitNumber == 1 &&
			Wall->PanelLinks[7].CircuitNumber == 2 && Wall->PanelLinks.Last().CircuitNumber == 5 &&
			Wall->PanelLinks.Last().PanelWatts == 315.f;
	};
	auto TowerInstances = [](ATSAVLEDWall* Wall)
	{
		TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(Wall);
		int32 Count = 0;
		for (const auto* Mesh : Meshes)
			if (Mesh->GetName().StartsWith(TEXT("FT8045"))) Count += Mesh->GetInstanceCount();
		return Count;
	};
	if (!HasPower(ConfiguredWall) || TowerInstances(ConfiguredWall) < 100)
		return Fail(TEXT("power grouping or tower preview"));
	const FGuid DraftId = ConfiguredId;
	UndoClicked();
	if (ConfiguredWall) return Fail(TEXT("single-step creation undo"));
	RedoClicked();
	if (!IsValid(ConfiguredWall) || !DraftId.IsValid() || ConfiguredId != DraftId ||
		ConfiguredWall->PanelLinks.Num()!=31 || ConfiguredWall->GetWallResolutionPixels()!=FIntPoint(1024,512))
		return Fail(TEXT("reopen after redo"));
	if (!HasPower(ConfiguredWall) || TowerInstances(ConfiguredWall) < 100)
		return Fail(TEXT("power grouping or tower preview after redo"));

	// Temporary draft actor only. Check old surface-only files and both
	// support choices without adding an extra command to the undo history.
	const FString DraftPower = ConfiguredWall->CaptureTSAVState();
	const FString Legacy = ConfiguredWall->ATSAVMediaSurfaceActor::CaptureTSAVState();
	if (!ConfiguredWall->RestoreTSAVState(Legacy) || ConfiguredWall->bPanelPowerConfirmed ||
		!ConfiguredWall->StylesBeforeBlank.IsEmpty() || ConfiguredWall->bUseFantekTowers || TowerInstances(ConfiguredWall) != 0 ||
		!ConfiguredWall->RestoreTSAVState(DraftPower) || !HasPower(ConfiguredWall))
		return Fail(TEXT("legacy route or support restore"));
	if (!FTSAVPixelMap::Review(*ConfiguredWall) || !HasPower(ConfiguredWall))
		return Fail(TEXT("cabinet mapping, UV sampling or patch persistence"));
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PIXEL_MAP_PASS offsets=1 mesh=1 blanks=1 links=1 resize=1 legacy=1"));
	if (ConfiguredWall->PanelEdgeStyles[0]!=ETSAVLEDPanelEdgeStyle::Disabled ||
		ConfiguredWall->StylesBeforeBlank.Num()!=1 || ConfiguredWall->StylesBeforeBlank.FindRef(0)!=ETSAVLEDPanelEdgeStyle::DiagonalBottomLeft)
		return Fail(TEXT("remember a blanked diagonal cut after actor state reload"));
	ConfiguredWall->bUseFantekTowers = false;
	const FString OnGround = ConfiguredWall->CaptureTSAVState();
	if (!ConfiguredWall->RestoreTSAVState(OnGround) || TowerInstances(ConfiguredWall) != 0 ||
		!ConfiguredWall->RestoreTSAVState(DraftPower) || TowerInstances(ConfiguredWall) < 100)
		return Fail(TEXT("ground support round trip"));
	// A partial column needs one set. An entirely empty column needs none.
	auto VerifySupport = [](const ATSAVLEDWall* Wall,int32 Count,int32 Towers)
	{
		auto Parent=MakeShared<FJsonObject>();
		Parent->SetStringField(TEXT("id"),TEXT("sample"));
		Parent->SetStringField(TEXT("name"),TEXT("Sample"));
		TArray<TSharedPtr<FJsonValue>> Items;
		Wall->AppendSupportDevices(Items,Parent);
		int Bars=0,Slings=0,Bows=0,Headers=0,Lifts=0;
		for (const auto& Item:Items)
		{
			const auto& Obj=Item->AsObject();
			const FString Key=Obj->GetStringField(TEXT("key"));
			const int Qty=Obj->GetIntegerField(TEXT("qty"));
			if(Key.StartsWith(TEXT("led:flybar:")))Bars+=Qty;
			if(Key.StartsWith(TEXT("rig:gac-flex")))Slings+=Qty;
			if(Key.StartsWith(TEXT("rig:shackle")))Bows+=Qty;
			if(Key.StartsWith(TEXT("f34:")))
			{
				if (Key.EndsWith(TEXT(" (black)"))!=Wall->bBlackFlownTruss) return false;
				Headers+=Qty;
			}
			if(Key.StartsWith(TEXT("prox:")))Lifts+=Qty;
		}
		return Wall->SupportColumnCount()==Count && Bars==Count && Bows==Count && Slings==Count &&
			(Headers>0)==(Count>0) && Lifts==Towers && (Count==0||Parent->GetArrayField(TEXT("supportPoints")).Num()==2);
	};
	auto SilverInstances=[](ATSAVLEDWall* Wall)
	{
		TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(Wall);
		for (const auto* Mesh:Meshes)
			if (Mesh->GetName().StartsWith(TEXT("LED F34 chords"))) return Mesh->GetInstanceCount();
		return 0;
	};
	if (!VerifySupport(ConfiguredWall,8,2) || HeaderControls->GetVisibility()!=ESlateVisibility::Visible)
		return Fail(TEXT("tower rig takeoff or color control"));
	const int32 TowerSilver=SilverInstances(ConfiguredWall);
	HeaderDraft.bBlack=true;
	ApplyFieldsToWall(*ConfiguredWall);
	const FString BlackTowers=ConfiguredWall->CaptureTSAVState();
	if (!ConfiguredWall->RestoreTSAVState(DraftPower) || ConfiguredWall->bBlackFlownTruss ||
		!ConfiguredWall->RestoreTSAVState(BlackTowers) || !ConfiguredWall->bBlackFlownTruss ||
		!VerifySupport(ConfiguredWall,8,2) || TowerInstances(ConfiguredWall)<100 ||
		SilverInstances(ConfiguredWall)>=TowerSilver)
		return Fail(TEXT("tower header color, geometry, persistence or inventory"));
	SupportCombo->SetSelectedIndex(2);
	RefreshSummaryAndCanvas();
	if (HeaderControls->GetVisibility()!=ESlateVisibility::Visible || !HeaderDraft.bBlack)
		return Fail(TEXT("stock flown LED truss color control"));
	HeaderDraft.bBlack=false;
	ApplyFieldsToWall(*ConfiguredWall);
	const int32 SilverHeader=SilverInstances(ConfiguredWall);
	HeaderDraft.bBlack=true;
	ApplyFieldsToWall(*ConfiguredWall);
	// Silver shackles remain after the header tubes switch to the dark batch.
	const int32 Hardware=SilverInstances(ConfiguredWall);
	if (!ConfiguredWall->bBlackFlownTruss || !VerifySupport(ConfiguredWall,8,0) || Hardware<=0 || Hardware>=SilverHeader)
		return Fail(TEXT("black LED header geometry or inventory"));
	for(int32 Row=0;Row<ConfiguredWall->Rows;++Row)
		ConfiguredWall->PanelEdgeStyles[Row*ConfiguredWall->Columns]=ETSAVLEDPanelEdgeStyle::Disabled;
	const FString InAir=ConfiguredWall->CaptureTSAVState();
	if(!ConfiguredWall->RestoreTSAVState(Legacy) || ConfiguredWall->bBlackFlownTruss ||
		!ConfiguredWall->RestoreTSAVState(InAir)||!ConfiguredWall->bFlown||!ConfiguredWall->bBlackFlownTruss||TowerInstances(ConfiguredWall)!=0||
		!VerifySupport(ConfiguredWall,7,0)||!ConfiguredWall->RestoreTSAVState(OnGround)||!VerifySupport(ConfiguredWall,0,0)||
		!ConfiguredWall->RestoreTSAVState(DraftPower)||!VerifySupport(ConfiguredWall,8,2))
		return Fail(TEXT("flown header and interrupted columns"));
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_LED_RIG_PASS trussColor=1 inventory=1 legacy=1"));


	FActorSpawnParameters PanelParams;
	PanelParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Unit = GetWorld()->SpawnActor<ATSAVLEDPanel>(ATSAVLEDPanel::StaticClass(), FTransform::Identity, PanelParams);
	if (!Unit) return Fail(TEXT("single cabinet spawn"));
	Unit->PanelWatts = 178.f;
	Unit->WidthCm = 62.5f;
	Unit->ResolutionX = 192;
	Unit->bPanelPowerConfirmed = true;
	const FString Cabinet = Unit->CaptureTSAVState();
	Unit->WidthCm = 50.f;
	Unit->ResolutionX = 128;
	const bool bCabinetOK = Unit->RestoreTSAVState(Legacy) && !Unit->bPanelPowerConfirmed &&
		Unit->RestoreTSAVState(Cabinet) && Unit->bPanelPowerConfirmed && Unit->PanelWatts == 178.f &&
		Unit->WidthCm == 62.5f && Unit->ResolutionX == 192;
	Unit->Destroy();
	if (!bCabinetOK) return Fail(TEXT("single cabinet persistence"));
	UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_LED_POWER_SUPPORT_SUCCESS"));
	UndoClicked();
	OpenForWall(Original);
	if (Original->CaptureTSAVState()!=Before || GetPanelCellCount()!=Original->Columns*Original->Rows)
		return Fail(TEXT("original wall unchanged"));
	UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_LED_DRAFT_WORKFLOW_SUCCESS"));
	return true;
}
#endif
