// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

namespace TSAVLightAim
{
	/** Indices from stage right to stage left, then downstage to upstage, then low to high.
	 *  Co-located lights keep selection order. Positions are world-space fixture origins. */
	TSAVPREVISRUNTIME_API TArray<int32> StageOrder(TConstArrayView<FVector> Positions);

	/** Equally spaced points indexed by the original fixture order. Drag direction is irrelevant.
	 *  Cross-shoot reverses the spread. One fixture gets the midpoint. Invalid coordinates return no targets. */
	TSAVPREVISRUNTIME_API TArray<FVector> LineTargets(TConstArrayView<FVector> Positions,
		const FVector& Start, const FVector& End, bool bCrossShoot);

#if !UE_BUILD_SHIPPING
	bool CheckGeometry();
#endif
}
