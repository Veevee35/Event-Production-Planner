// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Rigging/TSAVF34.h"
#include "TSAVF34Widget.generated.h"

struct TSAVPREVISRUNTIME_API FTSAVF34Panel
{
	static TSharedRef<SWidget> TrussColor(bool& bBlack, TFunction<void()> Changed);

	/** Supply live stage width in cm. Only a drape supplies its automatic spacing toggle. */
	static TSharedRef<SWidget> Build(FTSAVF34Settings& S, TFunction<void()> Changed,
		TFunction<float()> AutoWidthCm, bool* AutoDrapeSpacing=nullptr, bool bLEDHeader=false);
};

UCLASS()
class UTSAVF34Widget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<ATSAVF34Rig> Editing;
	FVector Placement = FVector::ZeroVector;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	FTSAVF34Settings Draft;
	FString Error;
	double X = 0, Y = 0, Z = 5, Yaw = 0;
	void Apply(bool bNew);
};
