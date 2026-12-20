// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TSAVStateSerializable.h"
#include "TSAVBasicLights.generated.h"

class ULocalLightComponent;

/** Visible, pickable, unpatched house lights with undo and document state. */
UCLASS(Abstract)
class TSAVPREVISRUNTIME_API ATSAVBasicLight : public AActor, public ITSAVStateSerializable
{
	GENERATED_BODY()
public:
	virtual FString CaptureTSAVState() const override;
	virtual bool RestoreTSAVState(const FString& State) override;
	float Read(FName Attribute) const;
	void Set(FName Attribute, float Value);
	void SetRGB(FLinearColor Value);
	ULocalLightComponent* GetLamp() const { return Lamp.Get(); }
	virtual void OnConstruction(const FTransform& Transform) override;
protected:
	void SetupLamp(ULocalLightComponent* InLamp, const FVector& BodyDimensions, const TCHAR* Shape);
private:
	void Refresh();
	UPROPERTY() TObjectPtr<ULocalLightComponent> Lamp;
	FLinearColor RGB = FLinearColor::White;
	float Level = .6f, Zoom = .5f, Focus = .8f;
};

UCLASS()
class TSAVPREVISRUNTIME_API ATSAVBasicPoint final : public ATSAVBasicLight
{
	GENERATED_BODY()
public:
	ATSAVBasicPoint();
};

UCLASS()
class TSAVPREVISRUNTIME_API ATSAVBasicSpot final : public ATSAVBasicLight
{
	GENERATED_BODY()
public:
	ATSAVBasicSpot();
};

UCLASS()
class TSAVPREVISRUNTIME_API ATSAVBasicRect final : public ATSAVBasicLight
{
	GENERATED_BODY()
public:
	ATSAVBasicRect();
};
