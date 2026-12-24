// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "TSAVArtNetOutput.generated.h"

class FSocket;
class FInternetAddr;
class ATSAVDMXFixture;
class UDMXEntityFixturePatch;

struct FTSAVArtRoute
{
	FString Adapter=TEXT("0.0.0.0");
	FString Nodes;
	int32 First=1, Port=0, Count=1;
	bool operator==(const FTSAVArtRoute& R) const = default;
};
struct FTSAVArtPatchEntry
{
	TWeakObjectPtr<UDMXEntityFixturePatch> Patch;
	FName Profile;
	int32 Universe=0, Address=0, Span=0, Mode=0;
	bool operator==(const FTSAVArtPatchEntry& R) const = default;
};
struct FTSAVArtReview
{
	TMap<TWeakObjectPtr<ATSAVDMXFixture>,FTSAVArtPatchEntry> Lights;
	TMap<int32,TArray<uint8>> Frames;
	TArray<FString> Summary;
	FString Error;
	int32 Outside=0;
};

/** Local, deliberately unarmed on launch. Only this instance owns the direct unicast socket. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVArtNetOutput final : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return Socket!=nullptr && Super::IsTickable(); }
	void FitPatch(FTSAVArtRoute& Route) const;
	bool Review(const FTSAVArtRoute& Route,FTSAVArtReview& Result);
	bool Start(const FTSAVArtRoute& Route,const FTSAVArtReview& Approved);
	void Stop(const FString& Reason=FString());
	void BeginBlind();
	void EndBlind();
	void SetDark(bool Value);
	bool Sending() const {return Socket!=nullptr;}
	bool IsDark() const;
	const FString& Message() const {return Note;}
	const FTSAVArtRoute& Settings() const {return Current;}
	uint64 Sent() const {return Packets;}
	static TArray<FString> Adapters();
private:
	enum class EFrame { Review, Live, Blackout, ValidateHeld };
	bool Collect(const FTSAVArtRoute& Route,FTSAVArtReview& Result,EFrame Frame);
	bool SendFrame();
	FSocket* Socket=nullptr;
	TArray<TSharedPtr<FInternetAddr>> Targets;
	FTSAVArtRoute Current;
	FTSAVArtReview Active;
	TMap<int32,TArray<uint8>> HeldLive, HeldBlackout;
	UPROPERTY(Transient) TObjectPtr<class UTSAVDMXFixtureCatalog> Catalog;
	FString Note;
	uint64 Packets=0;
	uint8 Sequence=0;
	double Credit=0;
	bool bDark=true;
};
