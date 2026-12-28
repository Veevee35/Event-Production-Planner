// Copyright TSAV. All Rights Reserved.

#pragma once

#include "Blueprint/UserWidget.h"
#include "CoreMinimal.h"
#include "TSAVLEDWall.h"
#include "Rigging/TSAVF34.h"

#include "TSAVLEDWallConfiguratorWidget.generated.h"

class ATSAVVideoSwitcher;
class UBorder;
class UButton;
class UCheckBox;
class UComboBoxString;
class UEditableTextBox;
class UMediaSource;
class UScrollBox;
class UTextBlock;
class UTSAVLEDPanelDefinition;
class UUniformGridPanel;
class UVerticalBox;
struct FTSAVBackdropSpec;

/**
 * Full-screen, packaged-build counterpart to the editor LED Wall Builder.
 * It deliberately depends only on runtime modules and writes through the
 * command subsystem so every applied configuration participates in undo/redo
 * and .tsav persistence.
 */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVLEDWallConfiguratorWidget final : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Load a wall into the configurator. The widget may already be in the viewport. */
	void OpenForWall(ATSAVLEDWall* Wall);

	/** Edit an isolated copy before the event exists. Only Use backdrop returns the draft to the wizard. */
	static void OpenBackdrop(APlayerController* Player, const FTSAVBackdropSpec& Draft, TFunction<void(const FTSAVBackdropSpec&)> OnAccepted);

	UFUNCTION(BlueprintCallable, Category = "Event Production Planner|LED Wall")
	void CloseConfigurator();

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|LED Wall")
	ATSAVLEDWall* GetConfiguredWall() const { return ConfiguredWall; }

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|LED Wall")
	int32 GetPanelCellCount() const { return PanelCellCount; }

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|LED Wall")
	int32 GetPanelDefinitionCount() const { return AvailablePanelDefinitions.Num(); }

#if !UE_BUILD_SHIPPING
	/** Exercise draft editing and history during the isolated packaged validation run. */
	bool ValidateDraftWorkflow();
	static bool ValidateStageEdits(ATSAVLEDWall* Target, FString& Error);
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;
	virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& Event) override;

private:
#if !UE_BUILD_SHIPPING
	bool ValidateBackdropWorkflow();
#endif
	static UTSAVLEDWallConfiguratorWidget* CreateBackdropEditor(APlayerController* Player, const FTSAVBackdropSpec& Draft,
		TFunction<void(const FTSAVBackdropSpec&)> OnAccepted);
	void ReleaseBackdrop();
	bool bBackdrop = false;
	TFunction<void(const ATSAVLEDWall&)> ReturnBackdrop;

	void BuildLayout();
    void UnitsChanged();
    bool bFeetFields=false;
    UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> UnitCaptions;
    TArray<FString> UnitBaseLabels,Hints;
	void LoadFromWall();
	void ApplyFieldsToWall(ATSAVLEDWall& Wall);
	void ResizeLayoutData(int32 NewColumns, int32 NewRows);
	void RebuildPanelGrid();
	FIntPoint PanelAt(const FVector2D& ScreenPosition, bool bClamp) const;
	void BeginPanelDrag(FIntPoint Start, bool bExtend, bool bToggle);
	void UpdatePanelDrag(FIntPoint End);
	void FinishPanelDrag(bool bCancel);
	void RefreshSelectionCount();
	void RefreshPanelFields();
	void RefreshHeaderControls();
	FTSAVF34Settings HeaderDraft;
	float HeaderWidthCm=0;
	UPROPERTY(Transient)
	TObjectPtr<class UNativeWidgetHost> HeaderControls;
	bool CommitPanelFields();
	void SetSelectedStyle(ETSAVLEDPanelEdgeStyle Style, bool bRestore = false);
	void RefreshSummaryAndCanvas();
	void UpdateControls();
	void ReloadAfterHistory();
	bool ValidateDraft(bool bRequireFit);
	void SetGridPreset(int32 NewColumns, int32 NewRows);
	void SetUniformBend(int32 Target);

	UFUNCTION()
	void BendColumnsClicked();
	UFUNCTION()
	void BendRowsClicked();
	UFUNCTION()
	void BendPanelsClicked();
	UFUNCTION()
	void FlattenClicked();

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> UniformAngle;

	UPROPERTY(Transient)
	TObjectPtr<class UNativeWidgetHost> CurvePreview;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlanCaption;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ProfileCaption;

	void RefreshCurvePreview();
	void ReadShape(FTSAVLEDShape& Shape) const;

	UFUNCTION()
	void WideClicked();

	UFUNCTION()
	void StandardClicked();

	UFUNCTION()
	void BannerClicked();

	UFUNCTION()
	void FitCanvasClicked();

	UFUNCTION()
	void OpenPixelMap();

	FTSAVBackdropSpec PixelDraft() const;

	void StagePixelMap(const FTSAVBackdropSpec& Map);

	UFUNCTION()
	void FieldCommitted(const FText& Text, ETextCommit::Type How);

	UFUNCTION()
	void LinkChanged(FString Name, ESelectInfo::Type How);

	UFUNCTION()
	void RouteChanged(FString Name, ESelectInfo::Type How);

	UFUNCTION()
	void MappingChanged(bool bEnabled);

	UFUNCTION()
	void PowerEdited(const FText& Value);

	UFUNCTION()
	void CircuitViewChanged(bool bEnabled);

	void RefreshAssetOptions();
	void RefreshRouteOptions();
	void UpdateUndoRedoButtons();
	bool ReadAndValidateDimensions(int32& OutColumns, int32& OutRows) const;
	bool DoesScreenFitCanvas() const;
	FIntPoint GetDraftWallResolution() const;
	FText GetWallSummary() const;
	FText GetCanvasStatus() const;
	FTransform MakePlacementTransform() const;
	FString GetFieldText(int32 Index) const;
	int32 GetIntField(int32 Index, int32 Fallback) const;
	float GetFloatField(int32 Index, float Fallback) const;
	void SetFieldText(int32 Index, const FString& Value);
	void SetStatus(const FText& Message, bool bSuccess);

	UFUNCTION()
	void CloseClicked();

	UFUNCTION()
	void ApplyClicked();

	UFUNCTION()
	void CreateNewClicked();

	UFUNCTION()
	void UndoClicked();

	UFUNCTION()
	void RedoClicked();

	UFUNCTION()
	void RefreshPreviewClicked();

	UFUNCTION()
	void SelectAllClicked();

	UFUNCTION()
	void ClearSelectionClicked();

	UFUNCTION()
	void ApplyStyleClicked();

	UFUNCTION()
	void ResetStyleClicked();

	UFUNCTION()
	void BlankClicked();

	UFUNCTION()
	void RestoreClicked();

	UFUNCTION()
	void PanelAnglesCommitted(const FText& Text, ETextCommit::Type How);

	UFUNCTION()
	void SplitCurveChanged(bool bSplit);

	UFUNCTION()
	void ApplyPanelAnglesClicked();

	UFUNCTION()
	void ResetPanelAnglesClicked();

	UFUNCTION()
	void HandlePanelCellClicked(int32 Column, int32 Row);

	UFUNCTION()
	void PanelPresetChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UFUNCTION()
	void PanelStyleChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UPROPERTY(Transient)
	TObjectPtr<ATSAVLEDWall> ConfiguredWall;

	/** Ordered text fields; the implementation owns the stable field indexes. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UEditableTextBox>> Fields;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> PanelPresetCombo;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> PanelStyleCombo;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> LinkPatternCombo;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> SubpixelCombo;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> SwitcherCombo;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> VideoBusCombo;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> MediaSourceCombo;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> ShowSeamsCheck;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> ConfirmPowerCheck;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> SupportCombo;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> CircuitViewCheck;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PowerSummaryText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SupportSummaryText;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> MappingCheck;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ApplyButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CreateButtonWidget;

	FGuid ConfiguredId;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> AutoPlayCheck;

	UPROPERTY(Transient)
	TObjectPtr<UUniformGridPanel> PanelGrid;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> CenterScroll;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UEditableTextBox>> PanelFields;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> PanelAngleTools;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> SplitCurveCheck;

	UPROPERTY(Transient)
	TObjectPtr<class UNativeWidgetHost> CanvasPreview;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SummaryText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CanvasStatusText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SelectionStatusText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EditingWallText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> UndoButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> RedoButton;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTSAVLEDPanelDefinition>> AvailablePanelDefinitions;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMediaSource>> AvailableMediaSources;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ATSAVVideoSwitcher>> AvailableSwitchers;

	TArray<ETSAVLEDPanelEdgeStyle> PanelEdgeStyles;
	TMap<int32, ETSAVLEDPanelEdgeStyle> StylesBeforeBlank;
	TArray<FTSAVLEDPanelBend> PanelBends;
	TArray<FIntPoint> CabinetPixelOffsets;
	TArray<FIntPoint> CabinetDataLinks;
	TArray<FString> LoadedPanelValues;
	TArray<bool> PanelSelection;
	TArray<FLinearColor> CellColors;
	TArray<bool> SelectionBeforeDrag;
	FIntPoint SelectionAnchor = FIntPoint::NoneValue;
	FIntPoint DragOrigin = FIntPoint::NoneValue;
	FIntPoint DragEnd = FIntPoint::NoneValue;
	bool bExtendDrag = false;
	bool bToggleDrag = false;
	int32 LayoutColumns = 1;
	int32 LayoutRows = 1;
	int32 PanelCellCount = 0;
	ETSAVLEDPanelEdgeStyle SelectedPanelStyle = ETSAVLEDPanelEdgeStyle::Square;
	bool bStatusSuccess = true;
};
