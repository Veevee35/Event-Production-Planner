// Copyright TSAV. All Rights Reserved.

#pragma once

#include "TSAVMediaSurfaceActor.h"

#include "TSAVLEDPanel.generated.h"

class UStaticMeshComponent;
class UTSAVLEDPanelDefinition;

/** A single, dimensionally editable LED cabinet with an assignable Media/NDI source. */
UCLASS(Blueprintable, meta = (DisplayName = "LED Panel"))
class TSAVLEDTOOLS_API ATSAVLEDPanel : public ATSAVMediaSurfaceActor
{
	GENERATED_BODY()

public:
	ATSAVLEDPanel();

	/** Maximum input power of one cabinet. Defaults are planning estimates. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Power", meta = (ClampMin = "1", ClampMax = "10000"))
	float PanelWatts = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Power", meta = (ClampMin = "0.01", ClampMax = "1"))
	float PanelPowerFactor = 0.95f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Power", meta = (ClampMin = "1", ClampMax = "1000"))
	float CircuitVolts = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Power", meta = (ClampMin = "1", ClampMax = "4096"))
	int32 PanelsPerCircuit = 8;

	/** Operator checked the electrical data against the product's specifications. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Power")
	bool bPanelPowerConfirmed = false;


	/** Reusable cabinet definition. Enable Use Panel Definition to drive the properties below from this asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Panel")
	TObjectPtr<UTSAVLEDPanelDefinition> PanelDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Panel")
	bool bUsePanelDefinition = false;

	/** Overall cabinet width in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Panel", meta = (ClampMin = "10.0", UIMin = "25.0", UIMax = "200.0", EditCondition = "!bUsePanelDefinition"))
	float WidthCm = 50.0f;

	/** Overall cabinet height in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Panel", meta = (ClampMin = "10.0", UIMin = "25.0", UIMax = "200.0", EditCondition = "!bUsePanelDefinition"))
	float HeightCm = 50.0f;

	/** Cabinet depth in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Panel", meta = (ClampMin = "1.0", UIMin = "2.0", UIMax = "30.0", EditCondition = "!bUsePanelDefinition"))
	float DepthCm = 8.0f;

	/** Width of the visible cabinet bezel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Panel", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0", EditCondition = "!bUsePanelDefinition"))
	float BezelCm = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Pixels", meta = (ClampMin = "1", EditCondition = "!bUsePanelDefinition"))
	int32 ResolutionX = 128;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Event Production Planner|LED|Pixels", meta = (ClampMin = "1", EditCondition = "!bUsePanelDefinition"))
	int32 ResolutionY = 128;

	UFUNCTION(BlueprintPure, Category = "Event Production Planner|LED|Pixels")
	FVector2D GetPixelPitchMm() const;

	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;

public:
	virtual FIntPoint GetNativePixelResolution() const override;
	float GetEffectiveWidthCm() const;
	float GetEffectiveHeightCm() const;
	float GetEffectiveDepthCm() const;
private:
	float GetEffectiveBezelCm() const;
	void UpdateGeometry();
	void SetBox(UStaticMeshComponent* Component, const FVector& SizeCm, const FVector& LocationCm) const;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|LED|Components")
	TObjectPtr<UStaticMeshComponent> Backing;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|LED|Components")
	TObjectPtr<UStaticMeshComponent> TopBezel;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|LED|Components")
	TObjectPtr<UStaticMeshComponent> BottomBezel;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|LED|Components")
	TObjectPtr<UStaticMeshComponent> LeftBezel;

	UPROPERTY(VisibleAnywhere, Category = "Event Production Planner|LED|Components")
	TObjectPtr<UStaticMeshComponent> RightBezel;
};
