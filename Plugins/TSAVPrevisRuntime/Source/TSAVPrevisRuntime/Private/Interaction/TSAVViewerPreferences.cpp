// Copyright TSAV. All Rights Reserved.
#include "TSAVViewerPreferences.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"

namespace TSAVViewerConfig
{
	constexpr const TCHAR* Section=TEXT("EventProductionPlanner.Viewer");
	using K=ETSAVViewerKey;
	struct FCommand { const TCHAR* Name; const TCHAR* Title; FKey Default; };
	static const FCommand& Command(int32 Index)
	{
		static const FCommand Commands[]={
			{TEXT("Forward"),TEXT("Fly forward"),EKeys::W},{TEXT("Back"),TEXT("Fly backward"),EKeys::S},
			{TEXT("Left"),TEXT("Fly left"),EKeys::A},{TEXT("Right"),TEXT("Fly right"),EKeys::D},
			{TEXT("Lower"),TEXT("Fly down"),EKeys::Q},{TEXT("Raise"),TEXT("Fly up"),EKeys::E},
			{TEXT("Frame"),TEXT("Focus on selection"),EKeys::F},{TEXT("Home"),TEXT("Fit the room"),EKeys::Home},
			{TEXT("Move"),TEXT("Move tool"),EKeys::W},{TEXT("Rotate"),TEXT("Rotate tool"),EKeys::E},
			{TEXT("Scale"),TEXT("Scale tool"),EKeys::R},{TEXT("Space"),TEXT("World / local"),EKeys::X},
			{TEXT("Delete"),TEXT("Delete selection"),EKeys::Delete},{TEXT("Insert"),TEXT("Insert cube"),EKeys::Insert},
			{TEXT("Duplicate"),TEXT("Duplicate selection"),EKeys::D},{TEXT("Undo"),TEXT("Undo"),EKeys::Z},
			{TEXT("Redo"),TEXT("Redo"),EKeys::Y},{TEXT("Save"),TEXT("Save   /   Shift for Save as"),EKeys::S},
			{TEXT("Open"),TEXT("Open project"),EKeys::O}
		};
		static_assert(UE_ARRAY_COUNT(Commands)==int32(K::Count));
		return Commands[Index];
	}
	static int32 Group(K Id) {return Id<K::Frame?0:Id<K::Duplicate?1:2;}
}

FTSAVViewerPreferences::FTSAVViewerPreferences() { ResetKeys(); }

void FTSAVViewerPreferences::ResetKeys()
{
	for (int32 I=0;I<Count;++I) Keys[I]=TSAVViewerConfig::Command(I).Default;
}

const TArray<FKey>& FTSAVViewerPreferences::Options()
{
	static const TArray<FKey> Choices={
		EKeys::A,EKeys::B,EKeys::C,EKeys::D,EKeys::E,EKeys::F,EKeys::G,EKeys::H,EKeys::I,EKeys::J,EKeys::K,
		EKeys::L,EKeys::M,EKeys::N,EKeys::O,EKeys::P,EKeys::Q,EKeys::R,EKeys::S,EKeys::T,EKeys::U,EKeys::V,
		EKeys::W,EKeys::X,EKeys::Y,EKeys::Z,EKeys::Home,EKeys::End,EKeys::Insert,EKeys::Delete,EKeys::PageUp,
		EKeys::PageDown,EKeys::Up,EKeys::Down,EKeys::Left,EKeys::Right};
	return Choices;
}

bool FTSAVViewerPreferences::Assign(ETSAVViewerKey Id,FKey Input)
{
	if (Id>=ETSAVViewerKey::Count || !Options().Contains(Input)) return false;
	using TSAVViewerConfig::Group;
	for(int32 I=0;I<Count;++I)
		if(Group(ETSAVViewerKey(I))==Group(Id) && Keys[I]==Input)
		{
			if(I!=int32(Id))Swap(Keys[I],Keys[int32(Id)]);
			return true;
		}
	Keys[int32(Id)]=Input;
	return true;
}

const TCHAR* FTSAVViewerPreferences::Title(ETSAVViewerKey Id)
{
	return TSAVViewerConfig::Command(int32(Id)).Title;
}

FString FTSAVViewerPreferences::Label(ETSAVViewerKey Id) const
{
	return Key(Id).GetDisplayName().ToString();
}

FTSAVViewerPreferences& FTSAVViewerPreferences::Current()
{
	static FTSAVViewerPreferences Settings=[]{
		FTSAVViewerPreferences S;
		if (!GConfig || GGameUserSettingsIni.IsEmpty() || FApp::IsUnattended()) return S;
		using TSAVViewerConfig::Section;
		auto Read=[](const TCHAR* Name,float& Target,float Min,float Max){
			float V;
			if (GConfig->GetFloat(TSAVViewerConfig::Section,Name,V,GGameUserSettingsIni) && FMath::IsFinite(V))
				Target=FMath::Clamp(V,Min,Max);
		};
		Read(TEXT("Speed"),S.Speed,100,20000);
		Read(TEXT("FieldOfView"),S.Fov,40,120);
		Read(TEXT("Sensitivity"),S.Mouse,.25f,3);
		Read(TEXT("Zoom"),S.Scroll,.25f,3);
		GConfig->GetBool(Section,TEXT("InvertY"),S.bInvert,GGameUserSettingsIni);
		GConfig->GetBool(Section,TEXT("Builder"),S.bBuilder,GGameUserSettingsIni);
		GConfig->GetBool(Section,TEXT("SharpVideo"),S.bSharpVideo,GGameUserSettingsIni);
		for(int32 I=0;I<Count;++I)
		{
			FString Value;
			if(GConfig->GetString(Section,TSAVViewerConfig::Command(I).Name,Value,GGameUserSettingsIni))
				S.Assign(ETSAVViewerKey(I),FKey(FName(*Value)));
		}
		return S;
	}();
	return Settings;
}

const FTSAVViewerPreferences& FTSAVViewerPreferences::Get() {return Current();}

void FTSAVViewerPreferences::Save() const
{
	Current()=*this;
	if (!GConfig || GGameUserSettingsIni.IsEmpty() || FApp::IsUnattended()) return;
	using TSAVViewerConfig::Section;
	GConfig->SetFloat(Section,TEXT("Speed"),Speed,GGameUserSettingsIni);
	GConfig->SetFloat(Section,TEXT("FieldOfView"),Fov,GGameUserSettingsIni);
	GConfig->SetFloat(Section,TEXT("Sensitivity"),Mouse,GGameUserSettingsIni);
	GConfig->SetFloat(Section,TEXT("Zoom"),Scroll,GGameUserSettingsIni);
	GConfig->SetBool(Section,TEXT("InvertY"),bInvert,GGameUserSettingsIni);
	GConfig->SetBool(Section,TEXT("Builder"),bBuilder,GGameUserSettingsIni);
	GConfig->SetBool(Section,TEXT("SharpVideo"),bSharpVideo,GGameUserSettingsIni);
	for(int32 I=0;I<Count;++I)
		GConfig->SetString(Section,TSAVViewerConfig::Command(I).Name,*Keys[I].GetFName().ToString(),GGameUserSettingsIni);
	GConfig->Flush(false,GGameUserSettingsIni);
}
