// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Rigging/TSAVF34.h"
#include "TSAVLEDWall.h"
#include "TSAVBackdropWall.generated.h"

/** One selectable LED object, including its deck shoes or suspended header. */
UCLASS()
class TSAVPREVISRUNTIME_API ATSAVBackdropWall final : public ATSAVLEDWall
{
	GENERATED_BODY()
public:
	ATSAVBackdropWall();
	static constexpr double PickRiseCm = HeaderRiseCm + 83.5;
	static bool ValidateHeader(const FTSAVF34Settings& Settings, float WallWidthCm, FString& Error);
	/** Supply settings before rebuilding the cabinet layout. */
	void SetHeaderRig(const FTSAVF34Settings& Settings);
	const FTSAVF34Settings& GetHeaderRig() const { return HeaderRig; }
	void GetMotorPositions(TArray<FVector>& OutWorldCm) const;
	double StageRightTipY() const;
	virtual void AppendCeilingPicks(TArray<FVector>& Out) const override;

#if !UE_BUILD_SHIPPING
	static bool ValidateBackdropRig(UWorld* World, FString& Error);
#endif
private:
	virtual bool UsesBlackHeader() const override { return HeaderRig.bBlack; }
	virtual double UpdateFlownHeader(FVector Center, double WidthCm) override;
	virtual bool AppendFlownHeaderDevices(TArray<TSharedPtr<FJsonValue>>& Devices, const TSharedRef<FJsonObject>& Parent) const override;
	virtual UInstancedStaticMeshComponent* GroundRails() const override;
	virtual void WriteSupportState(FJsonObject& Root) const override;
	virtual bool ReadSupportState(const FJsonObject& Root) override;
	FTransform HeaderWorld() const;

	UPROPERTY() FTSAVF34Settings HeaderRig;
	UPROPERTY() FTSAVF34Assembly HeaderAssembly;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> BaseRails;
	FVector HeaderOffset = FVector::ZeroVector;
	double SpanCm = 0.;
	double SupportedWidthCm = 0.;
};
