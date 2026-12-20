// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "TSAVCeilingChains.generated.h"

class UProceduralMeshComponent;

/** Derived suspension geometry. It must not change equipment bounds, scene history,
 * supplied chain lengths or inventory when the room or trim height changes. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVCeilingChains final : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void Tick(float DeltaTime) override;
	virtual void Deinitialize() override;
	virtual TStatId GetStatId() const override;
	static void RefreshWorld(UWorld* World);
#if !UE_BUILD_SHIPPING
	static bool Check(UWorld* World);
#endif
private:
	struct FDrop
	{
		FVector Eye;
		double CeilingZ;
		bool operator==(const FDrop&) const = default;
	};

	void Refresh();
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Geometry;
	TArray<FVector> Sockets;
	TArray<FDrop> Drops, Next;
};
