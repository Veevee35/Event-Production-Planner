// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVStateSerializable.h"
#include "TSAVModel.generated.h"

class UProceduralMeshComponent;
class UStaticMeshComponent;

/** A self-contained mesh or a reference to an installed static mesh.
 * Coordinates stored in source units so the user can correct the up axis or
 * reference length without rereading the original file. Local +X is depth. */
USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVModelSpec
{
    GENERATED_BODY()

    UPROPERTY() int32 Version=1;
    UPROPERTY() FString Name;
    UPROPERTY() FString Key;
    UPROPERTY() bool bStage=false;
    UPROPERTY() bool bInventory=false;
    UPROPERTY() float MassKg=0.f;
    UPROPERTY() FString CookedPath;
    UPROPERTY() FString Payload;
    UPROPERTY() int32 Triangles=0;
    UPROPERTY() FVector SourceSize=FVector::ZeroVector;
    UPROPERTY() double UnitCm=1.;
    UPROPERTY() double Multiplier=1.;
    UPROPERTY() bool bYUp=false;
    UPROPERTY() int32 Turns=0;
    /** Version 2 saves the interior as min XYZ, max XYZ fractions on the source mesh.
     * Referencing source axes keeps picked faces attached when changing units, up axis or rotation. */
    UPROPERTY() TArray<double> RoomFractions;
    /** Upstage bearing clockwise from the top of the surface picker, independent of source-axis corrections. */
    UPROPERTY() double UpstageDeg=0.;

    bool Empty() const { return CookedPath.IsEmpty() && Payload.IsEmpty(); }
    bool Valid() const;
    /** Outer dimensions, including structural thickness and any geometry outside the room. */
    FVector SizeCm() const;
    bool HasRoomBounds() const;
    /** Physical size and yaw of the calibrated room axes nearest the event axes. */
    FVector InteriorSizeCm() const;
    double InteriorYaw() const;
    /** Centered stage-aligned footprint inside the actual walls for automatic layouts. */
    static FVector LayoutFor(const FVector& PickerSize,double Bearing);
    FVector LayoutSizeCm() const { return LayoutFor(RoomBoundsCm().GetSize(),UpstageDeg); }
    bool MapPerimeter(double CenterX,double SetbackCm,FVector& Position,FVector& Outward,FVector& Target,bool bManual=false) const;
    /** Picker coordinates in cm, relative to the oriented outer model's minimum corner. */
    FBox RoomBoundsCm() const;
    bool SetRoomBoundsCm(const FBox& Bounds);
    void ResetRoomBounds();
    /** Consecutive triples in the picker's coordinates. Cooked meshes may lack CPU-readable faces. */
    bool RoomTrianglesCm(TArray<FVector>& Vertices) const;
    static bool FromJson(const FString& Json,FTSAVModelSpec& Result);
#if !UE_BUILD_SHIPPING
    static bool CheckRoomBounds();
#endif
    // Empty path shows a platform picker. Failure leaves the previous choice untouched.
    static bool Import(const FString& Path,bool bIsStage,FTSAVModelSpec& Result,FString& Error);
    static bool UseMesh(const FString& Path,bool bIsStage,FTSAVModelSpec& Result,FString& Error);
    static void Meshes(TArray<FString>& Result);
    /** Each save creates a new copy. Relative names resolve only inside the room or stage shelf. */
    bool SaveModel(FString& FileName,FString& Error) const;
    static void SavedModels(bool bIsStage,TArray<FString>& FileNames);
    static bool ReadModel(const FString& FileName,bool bIsStage,FTSAVModelSpec& Result,FString& Error);
    static FString ModelFolder(bool bIsStage);
};

UCLASS()
class TSAVPREVISRUNTIME_API ATSAVModel final : public AActor, public ITSAVStateSerializable
{
    GENERATED_BODY()

public:
    ATSAVModel();
    bool Configure(const FTSAVModelSpec& Value);
    const FTSAVModelSpec& GetSpec() const { return Spec; }
    FVector GetSizeCm() const { return Spec.InteriorSizeCm()*GetActorScale3D().GetAbs(); }
    FTransform GetInteriorFrame() const;
    FBox GetInteriorWorldBounds() const;
    virtual FString CaptureTSAVState() const override;
    virtual bool RestoreTSAVState(const FString& State) override;
private:
    UPROPERTY() FTSAVModelSpec Spec;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> Geometry;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Asset;
};
