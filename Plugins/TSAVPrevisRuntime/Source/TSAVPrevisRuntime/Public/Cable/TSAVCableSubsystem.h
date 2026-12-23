// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TSAVCableSubsystem.generated.h"

struct FTSAVWirePreset
{
    const TCHAR* Id;
    const TCHAR* Label;
    const TCHAR* Connector;
    const TCHAR* Color;
};

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVCableSubsystem final : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    static void Catalog(const TSharedPtr<FJsonObject>& Result);
    void PlanWall(const TSharedPtr<FJsonObject>& Request,const TSharedPtr<FJsonObject>& Scene,const TSharedPtr<FJsonObject>& Result);
    static FString Category(const FString& Profile);
    bool IsHidden(const FString& Group);
    void Filter(const FString& Group,bool Hide);
    FString Focused,FocusName;
    TSet<FString> Hidden;
    bool ShowRun(const TSharedPtr<FJsonObject>& Run) const;
    bool PickRoute(class APlayerController* Viewer);
    bool HasRuns();
    bool IsRouting() const {return bDrawing;}
    void Click(AActor* Endpoint,FVector HitCm,bool bForceBend);
    void Hover(AActor* Endpoint,FVector HitCm);
    void Cancel();
    void Finish();
    void Back();
    void Start(AActor* From=nullptr);
    void Render(bool Visible);
    bool PreRun(const TArray<AActor*>& Actors,const struct FTSAVEventOptions& Options,
        const struct FTSAVEventLayout& Layout,TFunction<void(bool)>& Toggle);
    bool UpdatePreRun(const TArray<AActor*>& Actors, const TArray<AActor*>& Previous,
        const struct FTSAVEventOptions& Options,const struct FTSAVEventLayout& Layout,TFunction<void(bool)>& Toggle);
    void ConnectPort(AActor* Device,const FString& Label,const FString& Type,const FString& Direction);
    void RemovePort(const FString& Id);
    FString Describe() const;
    FString ViewportStatus() const;
    FString Stats();
    FString Ports(AActor* Device);
    TArray<TPair<FString,FString>> Outputs(AActor* Device);
    static FString NameOf(AActor* Device);
    static const TArray<FTSAVWirePreset>& Presets();
    const FTSAVWirePreset& Profile() const;
    void Choose(int32 Index);
    FString FromPort,ToPort,WireName,Signal;
    float Slack=10,Loop=.5,Limit=0,Amps=0,Weight=0;
    bool bDaisy=true,bFloor=false;
    TWeakObjectPtr<AActor> Head;
    FString Note;
    int32 Serial=0;
private:
    bool bDrawing=false,bHover=false;
    int32 PresetIndex=0,Version=-1;
    FGuid Session;
    TArray<FVector> Bends;
    FVector HeadHit=FVector::ZeroVector,Cursor=FVector::ZeroVector;
    TWeakObjectPtr<AActor> Highlight;
    TSharedPtr<FJsonObject> Plan,Cable;
    TMap<FString,TWeakObjectPtr<AActor>> Objects;
    TArray<FString> Added;
    uint64 ScannedFrame=MAX_uint64;
    FString Chain;
    double LastLength=0;
    bool Sync();
    bool Write();
    AActor* Find(const FString& Id);
    bool Resolve(const TSharedPtr<FJsonObject>& End,FVector& Out);
    double DistanceTo(FVector P) const;
};
