// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Components/MeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace TSAVScenery
{
	// The engine shape material has no packaged instanced-mesh shader.
	inline void Tint(UMeshComponent* Mesh, FColor Color, float Fill = 0.16f)
	{
		UMaterialInterface* Surface = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
		if (Surface)
		{
			if (auto* MID = Mesh->CreateDynamicMaterialInstance(0, Surface))
			{
				MID->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(Color));
				MID->SetScalarParameterValue(TEXT("Fill"), Fill);
			}
		}
	}
}
