// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class FJsonObject;

// Each planner instance owns just the process it started. No ticket, stop
// filename, executable, or working directory is accepted from the browser.
struct FTSAVCrewHost
{
    static bool Handle(TSharedPtr<FTSAVCrewHost>& Host, TSharedPtr<FTSAVCrewHost>& Relay, const TSharedPtr<FJsonObject>& Request,
                       const TSharedRef<FJsonObject>& Out,int32& Code);
    ~FTSAVCrewHost();
private:
    FProcHandle Process;
    FString Base, Bind, Booking, Error, Origin, Key, Phone, Cert;
    double Started=0;
    bool bStopping=false;
    FString RelayOrigin;

    void Start(const FString& Address,const FString& Invite=FString());
    void Stop();
    void Poll();
    void Clear();
};
