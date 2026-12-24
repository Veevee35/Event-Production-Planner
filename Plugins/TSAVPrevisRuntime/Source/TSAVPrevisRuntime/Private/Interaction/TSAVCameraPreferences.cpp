// Copyright TSAV. All Rights Reserved.
#include "TSAVCameraPreferences.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"

namespace TSAVCameraConfig
{
	constexpr const TCHAR* Section=TEXT("EventProductionPlanner.CameraOperator");
	struct FRate {const TCHAR* Name; float FTSAVCameraPreferences::*Value;};
	constexpr FRate Rates[]={{TEXT("Pan"),&FTSAVCameraPreferences::Pan},{TEXT("Tilt"),&FTSAVCameraPreferences::Tilt},
		{TEXT("Zoom"),&FTSAVCameraPreferences::Zoom},{TEXT("Iris"),&FTSAVCameraPreferences::Iris},{TEXT("Focus"),&FTSAVCameraPreferences::Focus}};
}

FTSAVCameraPreferences& FTSAVCameraPreferences::Current()
{
	static FTSAVCameraPreferences Active=[]{
		FTSAVCameraPreferences S;
		if (!GConfig || GGameUserSettingsIni.IsEmpty() || FApp::IsUnattended()) return S;
		using namespace TSAVCameraConfig;
		GConfig->GetInt(Section,TEXT("Controller"),S.Slot,GGameUserSettingsIni);
		if(S.Slot<INDEX_NONE || S.Slot>3)S.Slot=INDEX_NONE;
		float DeadZone=0.f;
		if(GConfig->GetFloat(Section,TEXT("DeadZone"),DeadZone,GGameUserSettingsIni) && FMath::IsFinite(DeadZone))
			S.Dead=FMath::Clamp(DeadZone,.1f,.45f);
		for (auto R:Rates)
		{
			float V;
			if (GConfig->GetFloat(Section,R.Name,V,GGameUserSettingsIni) && FMath::IsFinite(V))
				S.*R.Value=FMath::Clamp(V,.25f,3.f);
		}
		GConfig->GetBool(Section,TEXT("InvertTilt"),S.bInvertTilt,GGameUserSettingsIni);
		GConfig->GetBool(Section,TEXT("SwapLeft"),S.bSwapLeft,GGameUserSettingsIni);
		GConfig->GetBool(Section,TEXT("ReverseFocus"),S.bReverseFocus,GGameUserSettingsIni);
		return S;
	}();
	return Active;
}

const FTSAVCameraPreferences& FTSAVCameraPreferences::Get(){return Current();}

void FTSAVCameraPreferences::Save() const
{
	Current()=*this;
	if (!GConfig || GGameUserSettingsIni.IsEmpty() || FApp::IsUnattended()) return;
	using namespace TSAVCameraConfig;
	GConfig->SetInt(Section,TEXT("Controller"),Slot,GGameUserSettingsIni);
	GConfig->SetFloat(Section,TEXT("DeadZone"),Dead,GGameUserSettingsIni);
	for (auto R:Rates) GConfig->SetFloat(Section,R.Name,this->*R.Value,GGameUserSettingsIni);
	GConfig->SetBool(Section,TEXT("InvertTilt"),bInvertTilt,GGameUserSettingsIni);
	GConfig->SetBool(Section,TEXT("SwapLeft"),bSwapLeft,GGameUserSettingsIni);
	GConfig->SetBool(Section,TEXT("ReverseFocus"),bReverseFocus,GGameUserSettingsIni);
	GConfig->Flush(false,GGameUserSettingsIni);
}
