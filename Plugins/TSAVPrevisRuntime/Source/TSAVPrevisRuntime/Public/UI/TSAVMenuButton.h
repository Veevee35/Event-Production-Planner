// Copyright TSAV. All Rights Reserved.

#pragma once

#include "Components/Button.h"
#include "CoreMinimal.h"

#include "TSAVMenuButton.generated.h"

/** Commands exposed by the desktop application's top menus. */
UENUM()
enum class ETSAVMenuAction : uint8
{
	NewProject,
	SaveProject,
	LoadProject,
	Undo,
	Redo,
	DuplicateSelection,
	DeleteSelection,
	AddVenueFloor,
	AddStageDeck,
	AddScenicCube,
	AddTrussSegment,
	AddLEDWall,
	AddLEDPanel,
	AddDMXFixture,
	AddPointLight,
	AddSpotLight,
	AddRectLight,
	AddVideoSurface,
	AddVideoSwitcher,
	AddCamera,
	SelectView,
	WalkthroughView,
	TranslateTool,
	RotateTool,
	ScaleTool,
	ToggleCoordinateSpace,
	FrameSelection,
	OpenLightingShow,
	OpenSceneBuilder,
	OpenLaserPreview,
	OpenRigTools,
	OpenDMXConnections,
	GuidedEvent,
	ToggleUnits,
	SaveAs,
	Quit,
	Front,
	Top,
	Angle,
	Audience,
	FitAll,
	LightApply,
	LightWarm,
	LightBlue,
	LightWhite,
	LightOff,
	LightOn,
	FocusStage,
	SelectSwitcher,
	SelectScreen,
	SelectCamera,
	SelectLights,
	Presentation,
	HouseBright,
	HouseDim,
	ExportImage,
	ImageFolder,
	ExportLightPatch,
	ShowPlanner,
	CableOverlay,
	AudioTool,
	ProjectionTool,
	ImportRoom,
	ImportStage,
	EditModel,
	EditStage,
	EditF34,
	PowerPlan,
	RigPlan,
	LoadPlan,
	CoveragePlan,
	StockPlan,
	AddDrape,
	EditDrape,
	EditFOH,
	CableTool,
	QuickTools,
	EditLight,
	CableMap,
	AddFOH,
	OpenInspector,
	ArtNetOutput,
	ArtNetDark,
	OpenLightConsole,
	RoomSurfaces,
	EditCameraRiser,
	OpenLightPatch,
	EditShow,
	OpenTimeline,
	Settings,
	Multiview,
	CameraControl,
	CustomSeating,
	FindTool,
	FocusMarks,
	OutputReview,
	CrewPackets,
	DesignChecks,
	TruckPack,
	EventCalendar,
	Warehouse,
	FirstEvent66,
	CrewDesk,
	JoinCrew,

};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FTSAVMenuActionClicked, ETSAVMenuAction, Action);

/** Runtime menu row that retains the command represented by its label. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVMenuButton final : public UButton
{
	GENERATED_BODY()

public:
	void InitializeForAction(ETSAVMenuAction InAction);

	UPROPERTY(BlueprintAssignable)
	FTSAVMenuActionClicked OnActionClicked;

private:
	UFUNCTION()
	void HandleClicked();

	ETSAVMenuAction Action = ETSAVMenuAction::NewProject;
};
