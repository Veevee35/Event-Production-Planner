// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "TSAVPlanningSubsystem.generated.h"

class FSocket;
class FJsonObject;

UCLASS()
class TSAVPREVISRUNTIME_API UTSAVPlanningSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    FString OpenPlanner(bool Launch=true, FString Department=FString());
    FString OpenSchedule(bool Inventory=false, FName Focus=NAME_None);
    int32 Workspace65(bool Save);
    void SavedShowChanged();
    bool IsCableOverlayVisible() const { return bOverlay; }
    FString ToggleOverlay();
    void CablesChanged();
    void UnitsChanged();
    TSharedRef<FJsonObject> Snapshot() const;
private:
    struct FClient {
        FSocket* Connection=nullptr;
        TArray<uint8> Request, Response;
        double Started=0;
        int32 Sent=0;
    };
    bool Tick(float Delta);
    void Poll(FClient& Client);
    bool Handle(const FString& Path, const FString& Body, FString& Response, int32& Code);
    FSocket* Listener=nullptr;
    FString Origin,Secret;
    FString NextTab;
    TArray<FClient> Clients;
    FTSTicker::FDelegateHandle HandleTicker;
    bool bOverlay=true;
    TWeakPtr<class SWindow> PlannerWindow;
    TWeakPtr<class SWebBrowser> PlannerView;
    TWeakPtr<SWindow> ScheduleWindow;
    TWeakPtr<SWebBrowser> ScheduleView;
    TWeakPtr<SWindow> BeltpackWindow;
    void CloseBeltpack();
    TSharedPtr<struct FTSAVDeskMicrophone> DeskMicrophone;
    friend struct FTSAVCrewVideo;
    TSharedPtr<struct FTSAVCrewVideoLease> CrewVideoLease;
    TSharedPtr<struct FTSAVCrewHost> CrewHost;
    TSharedPtr<struct FTSAVCrewHost> CrewRelay;
    int32 CrewVideoSequence=0;
    void PumpDeskMicrophone();
    bool ControlDeskMicrophone(const TSharedPtr<FJsonObject>& Request,TSharedRef<FJsonObject> Out);
    bool HandleSchedule(const FString& Path,const FString& Body,TSharedRef<FJsonObject> Out,int32& Code);
    struct FDepartmentWindow
    {
        TWeakPtr<SWindow> Window;
        TWeakPtr<SWebBrowser> Browser;
    };
    TMap<FString,FDepartmentWindow> Detached;
    FString ShowWindowFor(const FString& URL,const FString& Department=FString(),
                          bool NewWindow=true,TOptional<FVector2D> DropPoint={});
    bool HasPlannerViews() const;
    void ClosePlannerTab(const FString& Department);
    void RemovePlannerTab();
    bool ControlWindow(const TSharedPtr<FJsonObject>& Request);
    void DockDepartment(const FString& Department);
    void NotifyViews(const FString& Script);
    void CloseWindow();
    bool HandleFiles(const FString& Path,const FString& Body,TSharedRef<FJsonObject> Out,int32& Code);
#if !UE_BUILD_SHIPPING
public:
    bool CaptureWindow();
private:
#endif
    int32 LastPlannerEdit=0;
    FGuid PlannerSession;
};
