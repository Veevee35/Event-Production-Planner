// Copyright TSAV. All Rights Reserved.

#pragma once

#include "Materials/MaterialInstanceDynamic.h"
#include "TSAVVideoMaterial.generated.h"

/** The picture moves independently of its mesh. Tell TSR to reject stale screen history. */
UCLASS(Transient)
class UTSAVVideoMaterial final : public UMaterialInstanceDynamic
{
	GENERATED_BODY()

public:
	static UTSAVVideoMaterial* CreateForSurface(UMaterialInterface* BaseMaterial, UObject* Outer)
	{
		UTSAVVideoMaterial* Instance = NewObject<UTSAVVideoMaterial>(Outer, NAME_None, RF_Transient);
		Instance->InitializeMID(BaseMaterial);
		return Instance;
	}

	virtual bool HasPixelAnimation() const override { return true; }
};
