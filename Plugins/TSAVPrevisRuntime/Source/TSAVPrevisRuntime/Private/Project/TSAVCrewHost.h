// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class FJsonObject;

// Each planner instance owns just the process it started. No ticket, stop
// filename, executable, or working directory is accepted from the browser.
struct FTSAVCrewHost
{
    static bool Handle(TSharedPtr<FTSAVCrewHost>& Slot, const TSharedPtr<FJsonObject>& Request,
                       const TSharedRef<FJsonObject>& Out,int32& Code);
    ~FTSAVCrewHost();
private:
    FProcHandle Process;
    FString Base, Bind, Booking, Error, Origin, Key, Phone, Cert;
    double Started=0;
    bool bStopping=false;

    void Start(const FString& Address);
    void Stop();
    void Poll();
    void Clear();
};
