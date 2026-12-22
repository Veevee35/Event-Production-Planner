// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "TSAVHouseLights.generated.h"

class ULightComponentBase;
class UMaterialInstanceDynamic;
class USpotLightComponent;

USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVHouseZone
{
	GENERATED_BODY()
	UPROPERTY() FString Name;
	UPROPERTY() float Level=1.f;
	UPROPERTY() float Kelvin=3200.f;
	bool operator==(const FTSAVHouseZone&) const = default;
};

USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVHouseSettings
{
	GENERATED_BODY()
	UPROPERTY() bool bEnabled=false;
	UPROPERTY() bool bBlackout=false;
	UPROPERTY() float Master=1.f;
	UPROPERTY() int32 Rows=3;
	UPROPERTY() int32 Columns=1;
	UPROPERTY() TArray<FTSAVHouseZone> Zones;

	FTSAVHouseSettings();
	bool operator==(const FTSAVHouseSettings&) const = default;
	bool IsValid() const;
	float Output(int32 Index) const
	{
		return bEnabled && !bBlackout && Zones.IsValidIndex(Index)?Master*Zones[Index].Level:0.f;
	}
	void Resize(int32 NewRows,int32 NewColumns);
	int32 ZoneAt(int32 Row,int32 Column,FIntPoint Grid) const;
};

/** Room-relative ceiling lights, derived from a single project setting. They do
 * not enter the patch, rental inventory, object list or placement bounds. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVHouseLights final : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual void Deinitialize() override;
	virtual TStatId GetStatId() const override;

	static constexpr double PitchCm=304.8;
	const FTSAVHouseSettings& GetSettings() const {return Settings;}
	void SetSettings(const FTSAVHouseSettings& Next);
	void BeginEdit();
	void EndEdit();
	bool Blackout(bool bBlackout);
	void Restore(const FTSAVHouseSettings& Next);
	/** Scene playback must not create undo entries or fight a manual fader edit. */
	bool ApplyPlayback(const FTSAVHouseSettings& Next);
	void RefreshRoom();
	FIntPoint GridSize() const {return Grid;}
	double CeilingHeight() const {return Size.Z;}
	bool HasRoom() const {return Grid.X>0 && Grid.Y>0;}
	bool IsOverLimit() const {return int64(Grid.X)*Grid.Y>4096;}
	bool IsActive() const {return Settings.bEnabled && HasRoom() && !IsOverLimit();}
#if !UE_BUILD_SHIPPING
	bool Check(FString& Error);
#endif
private:
	UFUNCTION() void SceneChanged();
	void Apply(const FTSAVHouseSettings& Next);
	void UpdateLevels();
	void Rebuild();
	void ClearGrid();
	void SuppressAmbient();
	void RestoreAmbient();
	void Record(const FTSAVHouseSettings& Previous);
	FTSAVHouseSettings Settings;
	TOptional<FTSAVHouseSettings> EditStart;
	FTransform Frame=FTransform::Identity;
	FVector Size=FVector::ZeroVector;
	FIntPoint Grid=FIntPoint::ZeroValue;
	float UntilRefresh=0;
	UPROPERTY(Transient) TObjectPtr<AActor> Rig;
	UPROPERTY(Transient) TArray<TObjectPtr<USpotLightComponent>> Lights;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Faces;
	TMap<TWeakObjectPtr<ULightComponentBase>,bool> Ambient;
	TMap<TWeakObjectPtr<UMaterialInstanceDynamic>,float> Fills;
};
