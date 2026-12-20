// Copyright TSAV. All Rights Reserved.
#include "Core/TSAVUnits.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CommandLine.h"

namespace TSAVUnits
{
    namespace
    {
        const TCHAR* const Section=TEXT("TenthSon.Previs.Display");
        bool bImperial=true;
        bool bLoaded=false;
    }
    bool Feet()
    {
        if(!bLoaded && GConfig && !GGameUserSettingsIni.IsEmpty())
        {
            GConfig->GetBool(Section,TEXT("Imperial"),bImperial,GGameUserSettingsIni);
#if !UE_BUILD_SHIPPING
            if(FParse::Param(FCommandLine::Get(),TEXT("TSAVMetric"))) bImperial=false;
            if(FParse::Param(FCommandLine::Get(),TEXT("TSAVFeet"))) bImperial=true;
#endif
            bLoaded=true;
        }
        return bImperial;
    }
    FSimpleMulticastDelegate& OnChanged()
    {
        static FSimpleMulticastDelegate Signal;
        return Signal;
    }
    void SetFeet(bool bFeet)
    {
        if(Feet()==bFeet)return;
        bImperial=bFeet;
        bLoaded=true;
        if(GConfig && !GGameUserSettingsIni.IsEmpty())
        {
            GConfig->SetBool(Section,TEXT("Imperial"),bImperial,GGameUserSettingsIni);
            GConfig->Flush(false,GGameUserSettingsIni);
        }
        OnChanged().Broadcast();
    }
}
