// Copyright TSAV. All Rights Reserved.

#pragma once

#include "Core/TSAVTypes.h"
#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "InputActionValue.h"

#include "TSAVPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
class UTSAVMainWidget;
class ATSAVTransformGizmoActor;
enum class ETSAVTransformMode : uint8;

/** Runtime controller that owns the input contexts and viewport interaction. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVPlayerController final : public APlayerController
{
	GENERATED_BODY()

public:
	ATSAVPlayerController();
	virtual void PlayerTick(float DeltaTime) override;
	/** Rebind the viewport without resetting the current fly speed on unrelated changes. */
	void ApplyViewerPreferences(bool bSetSpeed=true);

	/** Take over one timeline performer without moving the editor pawn or any live camera. */
	bool BeginBlocking(FGuid Id);
	void EndBlocking(bool bReopen=true);
	bool IsBlocking() const { return Blocking.IsValid(); }
	/** Both flying and locking the shot keep the camera detached from the performer. */
	bool IsBlockingFreeCamera() const;
	bool IsBlockingControllingCamera() const;
	virtual void UpdateHiddenComponents(const FVector& ViewLocation,TSet<FPrimitiveComponentId>& Hidden) override;

	/** Menu-callable transform and viewport controls. */
	void SetTransformTool(ETSAVTransformMode NewMode);
	ETSAVTransformMode GetTransformTool() const;
	void ToggleTransformCoordinateSpace();
	bool IsDraggingObject() const { return bDraggingGizmo; }
	bool ShowDesignGuides() const;
	void FrameSelection();
	void FrameAll();
	void ViewFront();
	void ViewAudience();
	void ViewTop();
	void ViewAngle();
	void ViewFrom(const FVector& Location, const FVector& Target);
	void ViewThroughCamera(AActor* CameraActor);
	void ReturnToEditorCamera();
	FString ExportLightingPatch();
	bool DuplicateSelected();
	bool DeleteSelected();
	class UTSAVLightPanel* GetLightPanel() const { return LightPanel.Get(); }
	/** The inspector and console share viewport gestures, but keep separate fixture selections. */
	void SetAimPanel(UTSAVLightPanel* Panel);
	UTSAVLightPanel* GetAimPanel() const;
	virtual EMouseCursor::Type GetMouseCursor() const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;

private:
	TSharedPtr<struct FTSAVBlockingControl> Blocking;
	void UpdateBlocking(float DeltaTime);
	void CreateRuntimeInputAssets();
	void MoveForward(const FInputActionValue& Value);
	void MoveRight(const FInputActionValue& Value);
	void MoveUp(const FInputActionValue& Value);
	void LookYaw(const FInputActionValue& Value);
	void LookPitch(const FInputActionValue& Value);
	void AdjustMoveSpeed(const FInputActionValue& Value);
	void ZoomLens(float Steps);
	void UpdateLens(float DeltaTime);
	void ResetLens();
	void BeginPan(const FInputActionValue& Value);
	void FrameShortcut(const FInputActionValue& Value);
	void HomeShortcut(const FInputActionValue& Value);
	void UpdateNavigationDrag();
	bool IsRoutingCable() const;
	void UpdateCablePointer(bool bClick);
	void DrawSelectionGroup() const;
	void StartLightBox(FVector2D Start, bool bAdd, bool bToggle);
	void UpdateLightBox(FVector2D End);
	void EndLightBox(bool bCancel);
	void DrawSelectionBounds(AActor* Member, FLinearColor Color, float Thickness) const;
	friend struct FTSAVBoxQA;
	void FrameBounds(const FBox& Bounds, const FRotator& Direction);
	FBox GetSceneBounds(bool bSelectionOnly) const;
	void PlaceView(const FVector& Eye, const FRotator& Direction, double Distance);
	bool CanUseShortcuts() const;
	bool CanEditScene() const;
	bool CanNavigate() const;
	bool IsWalkthrough() const;
	bool IsPresenting() const;
	AActor* EditableSelection(AActor* SelectedActor) const;
	bool IsCursorInViewport() const;
	bool IsShiftDown() const;
	void SelectAtCursor(const FInputActionValue& Value);
	void EndPrimaryInteraction(const FInputActionValue& Value);
	void ReturnToEditMode(const FInputActionValue& Value);
	void SetTranslateMode(const FInputActionValue& Value);
	void SetRotateMode(const FInputActionValue& Value);
	void SetScaleMode(const FInputActionValue& Value);
	void ToggleCoordinateSpace(const FInputActionValue& Value);
	void DeleteSelection(const FInputActionValue& Value);
	void DuplicateSelection(const FInputActionValue& Value);
	void UndoCommand(const FInputActionValue& Value);
	void RedoCommand(const FInputActionValue& Value);
	void SaveProject(const FInputActionValue& Value);
	void LoadProject(const FInputActionValue& Value);
	void SpawnCube(const FInputActionValue& Value);
	bool BeginGizmoDrag(const FVector2D& ScreenPosition);
	void BeginFloorDrag(AActor* Actor, const FVector2D& ScreenPosition);
	void UpdateGizmoDrag();
	void EndGizmoDrag(bool bCancel);
	bool GetCursorRay(FVector& OutOrigin, FVector& OutDirection, FVector2D* OutScreenPosition = nullptr) const;
	static bool GetAxisRayParameter(const FVector& RayOrigin, const FVector& RayDirection, const FVector& AxisOrigin, const FVector& AxisDirection, double& OutAxisParameter);
	bool IsControlDown() const;

	UFUNCTION()
	void HandleSelectionChanged(AActor* SelectedActor);

	UFUNCTION()
	void HandleModeChanged(ETSAVAppMode NewMode, ETSAVAppMode PreviousMode);

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> CommonMappingContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> EditMappingContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveForwardAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveRightAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveUpAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookYawAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookPitchAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> AdjustSpeedAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> PanAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> FrameAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> HomeAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SelectAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ReturnToEditAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> TranslateModeAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> RotateModeAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ScaleModeAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ToggleCoordinateSpaceAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> DeleteAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> DuplicateAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> UndoAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> RedoAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SaveAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LoadAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SpawnCubeAction;

	UPROPERTY(Transient)
	TObjectPtr<UTSAVMainWidget> MainWidget;

	UPROPERTY(Transient)
	TObjectPtr<class UTSAVLightPanel> LightPanel;

	UPROPERTY(Transient)
	TObjectPtr<ATSAVTransformGizmoActor> TransformGizmo;

	enum class ENavigationDrag : uint8 { None, Orbit, Pan };
	ENavigationDrag NavigationDrag = ENavigationDrag::None;
	FVector2D LastPointer = FVector2D::ZeroVector;
	double FocusDistance = 1500.0;
	float DefaultLensFov = 90.f;
	float TargetLensFov = 90.f;

	TWeakObjectPtr<AActor> DragActor;
	FTransform DragStartTransform;
	FVector DragAxisOrigin = FVector::ZeroVector;
	FVector DragWorldAxis = FVector::XAxisVector;
	FVector2D DragStartScreenPosition = FVector2D::ZeroVector;
	double DragStartAxisParameter = 0.0;
	int32 DragAxisIndex = 0;
	bool bDraggingGizmo = false;
	bool bBoxPending=false, bBoxAdd=false, bBoxToggle=false;
	TSharedPtr<class STSAVLightBox> BoxOverlay;
	TSharedPtr<class SWidget> AimOverlay;
	TWeakObjectPtr<UTSAVLightPanel> AimSource;
	void UpdateAimFeedback(UTSAVLightPanel* Panel);
	FVector2D BoxStart=FVector2D::ZeroVector, BoxEnd=FVector2D::ZeroVector;
	bool bDraggingOnFloor = false;
	bool bFloorThresholdPassed = false;
	FVector GrabPoint = FVector::ZeroVector;
	float TranslationGridSize = 10.0f;
	float RotationGridDegrees = 15.0f;
	float ScaleGridSize = 0.1f;
};
