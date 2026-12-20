// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

// Only presentation is converted. World transforms and geometry stay in cm,
// device ratings stay in kg and planner routes stay in metres.
namespace TSAVUnits
{
    TSAVPREVISRUNTIME_API bool Feet();
    TSAVPREVISRUNTIME_API void SetFeet(bool bFeet);
    TSAVPREVISRUNTIME_API FSimpleMulticastDelegate& OnChanged();
    inline double ToDisplay(double Cm){ return Cm / (Feet()?30.48:100.); }
    inline double ToCm(double Distance){ return Distance * (Feet()?30.48:100.); }
    inline double Short(double Cm){ return Feet()?Cm/2.54:Cm; }
    inline double ShortCm(double Detail){ return Feet()?Detail*2.54:Detail; }
    inline double ToWeight(double Kg){ return Feet()?Kg/.45359237:Kg; }
    inline double ToKg(double Weight){ return Feet()?Weight*.45359237:Weight; }
    inline const TCHAR* DistanceUnit(){ return Feet()?TEXT("ft"):TEXT("m"); }
    inline const TCHAR* DetailUnit(){ return Feet()?TEXT("in"):TEXT("cm"); }
    inline const TCHAR* WeightUnit(){ return Feet()?TEXT("lb"):TEXT("kg"); }
    inline FString Length(double Cm,int32 Decimals=2)
    {
        return FString::Printf(TEXT("%.*f %s"),FMath::Clamp(Decimals,0,8),ToDisplay(Cm),DistanceUnit());
    }
    inline FString Weight(double Kg,int32 Decimals=1)
    {
        return FString::Printf(TEXT("%.*f %s"),FMath::Clamp(Decimals,0,8),ToWeight(Kg),WeightUnit());
    }
    // Invariant numeric strings for edit fields, without locale-specific group separators.
    inline FString Number(double N,int32 Decimals=6)
    {
        FString S=FString::Printf(TEXT("%.*f"),FMath::Clamp(Decimals,0,9),N);
        if(S.Contains(TEXT("."))){while(S.RemoveFromEnd(TEXT("0"))){} S.RemoveFromEnd(TEXT("."));}
        return S==TEXT("-0")?FString(TEXT("0")):S;
    }
}
