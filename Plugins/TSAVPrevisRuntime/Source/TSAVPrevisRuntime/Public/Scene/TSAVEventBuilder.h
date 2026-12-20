// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVStateSerializable.h"
#include "Imports/TSAVModel.h"
#include "Rigging/TSAVF34.h"
#include "Stage/TSAVStage.h"
#include "Drape/TSAVDrape.h"
#include "Scene/TSAVBackdrop.h"
#include "Video/TSAVProjection.h"
#include "TSAVEventBuilder.generated.h"

class UInstancedStaticMeshComponent;
class UExponentialHeightFogComponent;

enum class ETSAVEventPreset : uint8 { Conference, Concert, Worship, Banquet };

enum class ETSAVDeskPosition : uint8 { Center, HouseLeft, HouseRight };
enum class ETSAVWallPlacement : uint8 { Both, HouseLeft, HouseRight };
enum class ETSAVEventLook : uint8 { Automatic, Daylight, Amber, Indigo, CyanPink };

/** Dimensions stay metric in the event model. The UI converts room dimensions to the operator's preferred units. */
struct TSAVPREVISRUNTIME_API FTSAVEventAudio
{
	FString Main = TEXT("meyer-leopard");
	FString Sub = TEXT("meyer-900lfc");
	FString Monitor = TEXT("meyer-mjf210");
	FString Fill = TEXT("meyer-ultrax40");
	FString Rack = TEXT("meyer-galaxy408");
	int32 MainPerSide = 4;
	int32 SubsPerSide = 1;
	int32 Monitors = 2;
	int32 Fills = 2;
	int32 RackUnits = 0;
	bool bFlown = true;
	int32 SplayDeg = 3;
	TArray<float> JointAnglesDeg;
	int32 TiltDeg = 6;
	float TopCm = 520;
	float ToeInDeg = 0;
	bool bTwoMotors = false;
	int32 PickPoint = 0; // 0 = direct down tilt. 1..13 = front to rear.
	bool bRotateFills = false;
	int32 ActivePick() const { return bFlown && !bTwoMotors ? PickPoint : 0; }
	float EffectiveTiltDeg() const;
};

struct TSAVPREVISRUNTIME_API FTSAVEventVideo
{
	float SideOffsetCm = 0;
	ETSAVWallPlacement Placement = ETSAVWallPlacement::Both;
	// Switching screen technology preserves both sets of dimensions in the draft.
	bool bProjection = false;
	float ProjectionBottomCm = 152.4f;
	FTSAVProjectionSpec Projection = []{
		FTSAVProjectionSpec Screen;
		Screen.Height=Screen.Width*9.f/16.f;
		Screen.bGuide=false;
		return Screen;
	}();
	int32 ConfidenceCount = 0;
	float ConfidenceInches = 55.f;
	int32 ConfidenceOutput[2] = {0,0};
	// Offsets from the front center of the deck in cm.
	TMap<int32,FVector2D> ConfidenceMoves;
	FName ConfidenceBus(int32 Index) const
	{
		static const FName Outputs[] = {TEXT("Program"), TEXT("Preview"), TEXT("Aux 1"), TEXT("Aux 2")};
		return Outputs[FMath::Clamp(ConfidenceOutput[Index],0,3)];
	}
	int32 Cameras = 2;
	// Pins use stage-relative floor coordinates (cm), independent of automatic room sizing.
	TMap<int32,FVector2D> CameraMoves;
	// A missing entry means floor-mounted. A raised camera keeps its original tripod height.
	TMap<int32,float> CameraRisers;
	// Keyed by physical position. Missing entries mean no operator deck and a tripod.
	TMap<int32,int32> OperatorStairs; // 0 rear, 1 map left, 2 map right
	TMap<int32,int32> PTZHeads;       // one or two cameras on a common pole
	static constexpr int32 MaxFeeds=12;
	static constexpr float PlateSide=45.72f, StairWidth=91.44f, Tread=27.94f;
	static int32 StairSteps(float Rise) { return FMath::Max(1,FMath::CeilToInt(Rise/20.32f-.001f)); }
	int32 FeedCount() const
	{
		int32 Total=Cameras;
		for (const auto& P:PTZHeads)
			if (P.Key>=0 && P.Key<Cameras && P.Value==2) ++Total;
		return Total;
	}
	// Second heads follow all primary shots, preserving the existing camera numbers.
	int32 SecondaryNumber(int32 Index) const
	{
		int32 Number=Cameras;
		for (int32 I=0;I<=Index;++I) if (PTZHeads.FindRef(I)==2) ++Number;
		return Number;
	}
	static constexpr float RiserSide=121.92f, DefaultRise=60.96f, MaxRise=121.92f;
	static constexpr float CameraHeight=225.f;
	int32 Columns = 8;
	int32 Rows = 5;
	float WidthMm = 500;
	float HeightMm = 500;
	int32 PixelsX = 128;
	int32 PixelsY = 128;
	float BottomCm = 180;
	bool bShowSeams = false;
	float PanelWatts = 200.f;
	float PanelPowerFactor = .95f;
	float CircuitVolts = 120.f;
	int32 PanelsPerCircuit = 8;
	bool bPanelPowerConfirmed = false;
	bool bUseFantekTowers = true;
	bool bFlown = false;
	bool bBlackFlownTruss = false;
};

/** Value snapshot for the wizard. Profile IDs resolve against the same DMX library as Add light. */
struct FTSAVEventLightOption
{
	FName Id;
	FString Name, Brand, Mode, Search;
	int32 Channels = 0;
	bool bReview = false;
	bool bPixels = false;
	bool bShowPack = false;
};

struct TSAVPREVISRUNTIME_API FTSAVEventRig
{
	bool bPerimeter = false;
	int32 UplightCount = 16;
	int32 UplightModel = 0;
	int32 UplightColor = 0;
	int32 Front = 4;
	int32 Rear = 4;
	int32 FrontModel = 0;
	int32 RearModel = 0;
	float TrimCm = 600;
	int32 StartUniverse = 1;
	int32 StartAddress = 1;
	int32 LevelPercent = 100;
	ETSAVEventLook Look = ETSAVEventLook::Automatic;
	// Zero-based patch order -> normalized XY on the inset room floor.
	TMap<int32,FVector2D> UplightMoves;
};

/** Riser and workstation are selected, positioned and saved as one FOH assembly. */
USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVFOHStage
{
	GENERATED_BODY()
	UPROPERTY() int32 TableCount = 1;
	// Existing shows retain their original desk and equipment footprint until converted.
	UPROPERTY() float LegacyTableWidth = 0.f;
	UPROPERTY() bool bEnabled = false;
	UPROPERTY() float Width = 487.68f;
	UPROPERTY() float Depth = 243.84f;
	UPROPERTY() float Height = 60.96f;
	UPROPERTY() bool bSkirt = true;
	// None, house left, house right, both sides, or behind the operators.
	UPROPERTY() int32 StairPlacement = 1;
	UPROPERTY() float StairWidth = 91.44f;
	UPROPERTY() int32 StairSteps = 0; // Zero follows the platform height.
	UPROPERTY() bool bStairRails = true;

	// Stage-facing edge in local desk coordinates. Cameras remain on the floor beyond it.
	static constexpr float FrontX = 78.f;
	static constexpr float TableLength = 243.84f; // Eight feet, independent of display units.
	static constexpr int32 MaxTables = 40; // Largest row fitting a 100 m deck.
	float TableSpan() const { return LegacyTableWidth>0.f ? LegacyTableWidth : TableCount*TableLength; }
	float FootprintWidth() const { return bEnabled ? Width : TableSpan(); }
	void SetTableCount(int32 Count)
	{
		LegacyTableWidth=0.f;
		TableCount=FMath::Clamp(Count,1,MaxTables);
		Width=FMath::Max(Width,TableSpan());
	}
	float Top() const { return bEnabled ? Height : 0.f; }
	int32 Treads() const;
	float SideReach(bool bLeft) const;
	float RearReach() const;
	float ExtraDepth() const;
	FTSAVStageSpec StageSpec() const;
	bool Plan(FTSAVStagePlan& Plan, FString& Error) const;
};

/** A unit is one chair, one standing place or one whole banquet table. */
struct FTSAVSeatingRules
{
	bool bCustom = false;
	int32 MaxAcross = 12;
	int32 RowsPerBlock = 12;
	float AisleWidthCm = 121.92f;
};

/** Zero dimensions request automatic sizing. Guests are exact, including partial rows and tables. */
struct TSAVPREVISRUNTIME_API FTSAVEventOptions
{
	FTSAVEventOptions() { Drape.Width=0; }
	bool bDrape = false;
	FTSAVDrapeSpec Drape;
	FTSAVFOHStage FOH;
	ETSAVEventPreset Preset = ETSAVEventPreset::Conference;
	int32 Guests = 120;
	int32 Format = 0;
	FTSAVSeatingRules Seating;
	bool bOutdoor = false;
	FTSAVStageSpec Stage;
	FTSAVF34Settings Truss;
	FTSAVModelSpec RoomImport;
	// Generated floors sit just above the workspace plane. Imported floors are aligned to zero.
	double FloorSurfaceCm() const { return RoomImport.Empty() ? .5 : 0.; }
	FTSAVModelSpec StageImport;
	float StageWidthCm = 0;
	float StageDepthCm = 0;
	float RoomWidthCm = 0;
	float RoomDepthCm = 0;
	bool bLighting = true;
	bool bVideo = true;
	bool bAudio = true;
	bool bPreRunCables = true;
	bool bAdvanced = false;
	FTSAVEventAudio Audio;
	FTSAVEventVideo Video;
	FTSAVBackdropSpec Backdrop;
	bool HasVideo() const { return bVideo || Backdrop.bEnabled || Video.ConfidenceCount>0; }
	FTSAVEventRig Rig;
	ETSAVDeskPosition Desk = ETSAVDeskPosition::Center;
	float ExtraRearCm = 0;
	bool bCenterWideShot = true;
	bool bSeatedGuests = false;
	float DeckHeightCm = 0;
};

UENUM()
enum class ETSAVEventPiece : uint8
{
	Room, Seats, Rounds, SoundStack, Lectern, StageTrim, Backdrop, CameraStand, ScreenStand, ControlDesk, Band, Audience,
	Outdoor, Classroom, Chevron, Cabaret, Communal, CameraRiser, CameraPole, OperatorDeck
};

struct FTSAVUplightPoint
{
	static constexpr double SetbackCm = 30.48; // Surface to base center, one foot.
	FVector Position;
	FVector Outward;
	FLinearColor Color;
	FVector SurfaceTarget; // World point on the assigned wall or drape, independent of fixture height.
	bool bManual = false;
};

/** The same aisle-separated sections drive the schematic and the instanced scene. */
struct FTSAVAudienceSection
{
	FVector Center;
	float Width, Depth;
	int32 Guests, Columns, FirstRow;
};

struct TSAVPREVISRUNTIME_API FTSAVEventLayout
{
	ETSAVEventPiece Seating = ETSAVEventPiece::Seats;
	TArray<FTSAVAudienceSection> Sections;
	TArray<float> FillCenters;
	float MonitorInsetCm = 6;
	TArray<float> MonitorCenters;
	float UpstageCm = 130;
	float ApronCm = 285;
	float SideStairsCm = 0;
	float PAOffsetCm = 65;
	float FrontTrussX = 0;
	float RearTrussX = 0;
	float StageWidthCm = 0;
	float StageDepthCm = 0;
	float StageHeightCm = 0;
	float RoomWidthCm = 0;
	float RoomDepthCm = 0;
	int32 Lights = 0;
	int32 FirstUniverse = 0, FirstAddress = 0, LastUniverse = 0, LastAddress = 0;
	bool bReviewPatch = false;
	bool bHasPixels = false;
	TArray<FTSAVUplightPoint> Uplights;
	// Keep fixture creation, the DMX patch and cables in the same order.
	int32 LightsOnTruss(const FTSAVEventOptions& Options, bool bFront) const
	{
		if (!Options.bLighting) return 0;
		if (Options.bAdvanced) return bFront ? Options.Rig.Front : Options.Rig.Rear;
		return (Lights-Uplights.Num())/2;
	}
	float UplightPitchCm = 0;
	int32 Tables = 0;
	int32 Rows = 0;
	int32 Columns = 0;
	float ScreenWidthCm = 0;
	float ScreenHeightCm = 0;
	FBox BackdropBounds = FBox(ForceInit);
	FVector BackdropLocation = FVector::ZeroVector;
	TArray<FVector2D> BackdropPath;  // Audience-facing path, in world XY.
	float BackdropFaceWidthCm = 0;
	float BackdropFaceHeightCm = 0;
	float WingCm = 130;
	float WallHeightCm = 0;
	float DrapeX = 0;
	float DrapeWidth = 0;
	float DeskX = 0;
	float DeskY = 0;
	int32 ScreenCount = 0;
	int32 CameraCount = 0;
	FString CameraError;
	TArray<FVector> CameraPositions;
	TSet<int32> MovedCameras;
	TArray<FVector> ConfidencePositions;
	TSet<int32> MovedConfidence;
	TMap<int32,FString> ConfidenceConflicts;
	TMap<int32,FString> CameraConflicts;
	FVector CameraTarget(int32 Shot) const
	{
		const float Offset=Shot<2 ? 0.f : ((Shot%2) ? 1.f : -1.f)*(Shot<4 ? .25f : Shot<8 ? .36f : .15f);
		return FVector(StageDepthCm*(Shot==0 ? 0.f : Shot>=6 && Shot<=9 ? .14f : -.22f),
			StageWidthCm*Offset,StageHeightCm+(Shot ? 100.f : 135.f));
	}
	int32 AudioCount = 0;
	FVector ViewLocation = FVector::ZeroVector;
	FVector ViewTarget = FVector::ZeroVector;
};

/** Computes the layout without modifying a world. A build requires an empty project and is one edit. */
struct TSAVPREVISRUNTIME_API FTSAVEventBuilder
{
	static bool Plan(const FTSAVEventOptions& Options, FTSAVEventLayout& Layout, FString& Message);
	static bool MoveConfidence(FTSAVEventOptions& Options, const FTSAVEventLayout& Layout, int32 Index,
		FVector2D WorldXY, FString* Reason=nullptr);
	static bool MoveCamera(FTSAVEventOptions& Options, const FTSAVEventLayout& Layout, int32 Index,
		FVector2D WorldXY, FString* Reason=nullptr);
	/** Commit one floor position. The caller replans to preview it and can remove its map entry to reset. */
	static bool MoveUplight(FTSAVEventOptions& Options, const FTSAVEventLayout& Layout, int32 Index,
		FVector2D WorldXY, bool bSnap=true, FString* Reason=nullptr);
	static constexpr int32 MaxGuests = 20000;
	static constexpr int32 FormatCount = 3;
	static const TCHAR* FormatName(ETSAVEventPreset Preset, int32 Index);
	static int32 SeatsPerTable(ETSAVEventPiece Kind);
	using FLightOption = TSharedPtr<FTSAVEventLightOption>;
	static const TArray<FLightOption>& LightOptions(bool bFloor);
	static int32 UplightModelCount();
	static const TCHAR* UplightModelName(int32 Index);
	static int32 LightModelCount();
	static const TCHAR* LightModelName(int32 Index);
	static bool Build(UWorld* World, const FTSAVEventOptions& Options, FTSAVEventLayout& Layout, FString& Message);
};

/** Serializable dimensions, independent of the original wizard or placement of other actors. */
USTRUCT()
struct FTSAVEventPieceSettings
{
	GENERATED_BODY()

	UPROPERTY() int32 Version = 1;
	UPROPERTY() bool bWashWalls = false;
	UPROPERTY() bool bConcertRoom = false;
	UPROPERTY() ETSAVEventPiece Kind = ETSAVEventPiece::Room;
	UPROPERTY() float Width = 1;
	UPROPERTY() float Depth = 1;
	UPROPERTY() float Height = 1;
	UPROPERTY() int32 Count = 1;
	UPROPERTY() int32 Columns = 1;
	UPROPERTY() FColor Accent = FColor(23, 136, 164);
	/** Stable scene IDs of this camera riser's support, heads and optional operator deck. */
	UPROPERTY() TArray<FGuid> CameraParts;
};

/** One editable object per coherent section, with GPU instances for repeated geometry. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVEventScenery final : public AActor, public ITSAVStateSerializable
{
	GENERATED_BODY()

public:
	ATSAVEventScenery();
	bool Configure(const FTSAVEventPieceSettings& Settings, const FTSAVFOHStage& NewFOH = FTSAVFOHStage());
	const FTSAVFOHStage& GetFOHSpec() const { return FOH; }
	float GetFOHHeightCm() const { return FOH.Top(); }
	TArray<FTSAVStageItem> GetFOHItems() const;
	const FTSAVEventPieceSettings& GetSettings() const { return Piece; }
	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	bool bWashShadowBudget=false;
	void UpdateWashShadows(bool bActive);
	UPROPERTY() FTSAVEventPieceSettings Piece;
	UPROPERTY() FTSAVFOHStage FOH;
	UPROPERTY(Transient) TObjectPtr<UExponentialHeightFogComponent> OutdoorAir;
	UPROPERTY(Transient) TArray<TObjectPtr<class UStaticMeshComponent>> WashWalls;
	UPROPERTY(Transient) TArray<TObjectPtr<UInstancedStaticMeshComponent>> Furniture;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Dark;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Fabric;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Trim;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Metal;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rounds;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Upholstery;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Black;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Linen;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Skin;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Clothing;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> AccentClothing;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Hair;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Glass;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Lamps;
};
