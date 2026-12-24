// Copyright TSAV. All Rights Reserved.
#include "TSAVBlockingBindings.h"

#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"

namespace TSAVBlockingConfig
{
	using Action=ETSAVBlockingKey;
	constexpr auto Section=TEXT("EventProductionPlanner.Blocking");

	static FString Setting(int32 Index,bool bPad)
	{
		static const TCHAR* Names[]={
			TEXT("Forward"),TEXT("Back"),TEXT("Left"),TEXT("Right"),TEXT("Lower"),TEXT("Raise"),
			TEXT("Fast"),TEXT("Camera"),TEXT("Character"),TEXT("Record"),TEXT("Discard"),TEXT("Rewind"),TEXT("Exit")
		};
		static_assert(UE_ARRAY_COUNT(Names)==int32(Action::Count));
		return FString(bPad?TEXT("Pad"):TEXT("Key"))+Names[Index];
	}

	static float Rate(float Value)
	{
		return FMath::IsFinite(Value)?FMath::Clamp(Value,.25f,3.f):1.f;
	}
}

FTSAVBlockingBindings::FTSAVBlockingBindings()
	: Keys{EKeys::W,EKeys::S,EKeys::A,EKeys::D,EKeys::Q,EKeys::E,EKeys::LeftShift,
		EKeys::F,EKeys::C,EKeys::R,EKeys::BackSpace,EKeys::Home,EKeys::Escape}
	, Buttons{FKey(),FKey(),FKey(),FKey(),EKeys::Gamepad_LeftShoulder,EKeys::Gamepad_RightShoulder,
		EKeys::Gamepad_RightTriggerAxis,EKeys::Gamepad_RightThumbstick,EKeys::Gamepad_LeftThumbstick,
		EKeys::Gamepad_FaceButton_Bottom,EKeys::Gamepad_FaceButton_Left,EKeys::Gamepad_FaceButton_Top,
		EKeys::Gamepad_FaceButton_Right}
{
}

void FTSAVBlockingBindings::ResetKeys()
{
	const FTSAVBlockingBindings Defaults;
	for (int32 I=0;I<Count;++I)
	{
		Keys[I]=Defaults.Keys[I];
		Buttons[I]=Defaults.Buttons[I];
	}
}

const TArray<FKey>& FTSAVBlockingBindings::Options(bool bPad)
{
	static const TArray<FKey> Keyboard={
		EKeys::A,EKeys::B,EKeys::C,EKeys::D,EKeys::E,EKeys::F,EKeys::G,EKeys::H,EKeys::I,EKeys::J,
		EKeys::K,EKeys::L,EKeys::M,EKeys::N,EKeys::O,EKeys::P,EKeys::Q,EKeys::R,EKeys::S,EKeys::T,
		EKeys::U,EKeys::V,EKeys::W,EKeys::X,EKeys::Y,EKeys::Z,
		EKeys::Zero,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven,
		EKeys::Eight,EKeys::Nine,EKeys::Left,EKeys::Up,EKeys::Down,EKeys::Right,
		EKeys::LeftShift,EKeys::SpaceBar,EKeys::BackSpace,EKeys::Home,EKeys::End,EKeys::PageUp,EKeys::PageDown
	};
	static const TArray<FKey> Gamepad={
		EKeys::Gamepad_FaceButton_Bottom,EKeys::Gamepad_FaceButton_Right,EKeys::Gamepad_FaceButton_Left,
		EKeys::Gamepad_FaceButton_Top,EKeys::Gamepad_LeftShoulder,EKeys::Gamepad_RightShoulder,
		EKeys::Gamepad_LeftThumbstick,EKeys::Gamepad_RightThumbstick,EKeys::Gamepad_DPad_Left,
		EKeys::Gamepad_DPad_Up,EKeys::Gamepad_DPad_Down,EKeys::Gamepad_DPad_Right
	};
	return bPad?Gamepad:Keyboard;
}

bool FTSAVBlockingBindings::Editable(ETSAVBlockingKey Action,bool bPad)
{
	using K=ETSAVBlockingKey;
	if (Action>=K::Count) return false;
	return bPad?(Action>=K::Lower && Action!=K::Fast):Action!=K::Exit;
}

bool FTSAVBlockingBindings::Assign(ETSAVBlockingKey Action,bool bPad,const FKey& Input)
{
	if (!Editable(Action,bPad) || !Options(bPad).Contains(Input)) return false;
	FKey* Slots=bPad?Buttons:Keys;
	FKey& Target=Slots[int32(Action)];
	for (int32 I=0;I<Count;++I)
	{
		if (Slots[I]!=Input) continue;
		if (I!=int32(Action)) Swap(Target,Slots[I]);
		return true;
	}
	Target=Input;
	return true;
}

FString FTSAVBlockingBindings::Label(const FKey& Input)
{
	if (Input==EKeys::Gamepad_FaceButton_Bottom) return TEXT("A");
	if (Input==EKeys::Gamepad_FaceButton_Right) return TEXT("B");
	if (Input==EKeys::Gamepad_FaceButton_Left) return TEXT("X");
	if (Input==EKeys::Gamepad_FaceButton_Top) return TEXT("Y");
	if (Input==EKeys::Gamepad_LeftShoulder) return TEXT("LB");
	if (Input==EKeys::Gamepad_RightShoulder) return TEXT("RB");
	if (Input==EKeys::Gamepad_RightTriggerAxis) return TEXT("RT");
	if (Input==EKeys::Gamepad_LeftThumbstick) return TEXT("L3");
	if (Input==EKeys::Gamepad_RightThumbstick) return TEXT("R3");
	if (Input==EKeys::Gamepad_DPad_Left) return TEXT("D-pad left");
	if (Input==EKeys::Gamepad_DPad_Right) return TEXT("D-pad right");
	if (Input==EKeys::Gamepad_DPad_Up) return TEXT("D-pad up");
	if (Input==EKeys::Gamepad_DPad_Down) return TEXT("D-pad down");
	if (Input==EKeys::LeftShift) return TEXT("Shift");
	if (Input==EKeys::SpaceBar) return TEXT("Space");
	if (Input==EKeys::BackSpace) return TEXT("Backspace");
	if (Input==EKeys::PageUp) return TEXT("PgUp");
	if (Input==EKeys::PageDown) return TEXT("PgDn");
	if (Input==EKeys::Escape) return TEXT("Esc");
	return Input.GetDisplayName().ToString();
}

FString FTSAVBlockingBindings::Hint(ETSAVBlockingKey Action) const
{
	FString Result=Label(Key(Action));
	if (Pad(Action).IsValid()) Result+=TEXT(" / ")+Label(Pad(Action));
	return Result;
}

void FTSAVBlockingBindings::Read(const FConfigFile& File)
{
	using namespace TSAVBlockingConfig;
	for (const bool bPad : {false,true})
	{
		const auto& Choices=Options(bPad);
		for (int32 I=0;I<Count;++I)
		{
			FString Saved;
			if (!Editable(Action(I),bPad) || !File.GetString(Section,*Setting(I,bPad),Saved)) continue;
			// Reuse the same whitelist and conflict handling as the settings UI.
			if (const FKey* Match=Choices.FindByPredicate([&Saved](const FKey& Input){return Input.ToString()==Saved;}))
				Assign(Action(I),bPad,*Match);
		}
	}
	File.GetFloat(Section,TEXT("Mouse"),Mouse);
	File.GetFloat(Section,TEXT("Stick"),Stick);
	File.GetFloat(Section,TEXT("Fly"),Fly);
	File.GetFloat(Section,TEXT("Walk"),Walk);
	File.GetBool(Section,TEXT("Invert"),bInvert);
	Mouse=Rate(Mouse);
	Stick=Rate(Stick);
	Fly=Rate(Fly);
	Walk=Rate(Walk);
}

void FTSAVBlockingBindings::Write(FConfigFile& File) const
{
	using namespace TSAVBlockingConfig;
	for (const bool bPad : {false,true})
		for (int32 I=0;I<Count;++I)
			if (Editable(Action(I),bPad))
				File.SetString(Section,*Setting(I,bPad),*(bPad?Buttons[I]:Keys[I]).ToString());
	File.SetFloat(Section,TEXT("Mouse"),Mouse);
	File.SetFloat(Section,TEXT("Stick"),Stick);
	File.SetFloat(Section,TEXT("Fly"),Fly);
	File.SetFloat(Section,TEXT("Walk"),Walk);
	File.SetBool(Section,TEXT("Invert"),bInvert);
}

FTSAVBlockingBindings& FTSAVBlockingBindings::Current()
{
	static FTSAVBlockingBindings Active=[]{
		FTSAVBlockingBindings Result;
		if (!FApp::IsUnattended() && GConfig && !GGameUserSettingsIni.IsEmpty())
			if (const auto* File=GConfig->Find(GGameUserSettingsIni)) Result.Read(*File);
		return Result;
	}();
	return Active;
}

const FTSAVBlockingBindings& FTSAVBlockingBindings::Get()
{
	return Current();
}

void FTSAVBlockingBindings::Save() const
{
	auto& Active=Current();
	Active=*this;
	Active.Mouse=TSAVBlockingConfig::Rate(Mouse);
	Active.Stick=TSAVBlockingConfig::Rate(Stick);
	Active.Fly=TSAVBlockingConfig::Rate(Fly);
	Active.Walk=TSAVBlockingConfig::Rate(Walk);
	if (FApp::IsUnattended() || !GConfig || GGameUserSettingsIni.IsEmpty()) return;
	if (auto* File=GConfig->Find(GGameUserSettingsIni))
	{
		Active.Write(*File);
		GConfig->Flush(false,GGameUserSettingsIni);
	}
}

#if !UE_BUILD_SHIPPING
bool FTSAVBlockingBindings::Verify()
{
	using K=ETSAVBlockingKey;
	FTSAVBlockingBindings Draft;
	if (Draft.Hint(K::Camera)!=TEXT("F / R3") || Draft.Hint(K::Character)!=TEXT("C / L3")) return false;
	if (Draft.Assign(K::Exit,false,EKeys::Q) || Draft.Assign(K::Character,false,EKeys::Escape) ||
		Draft.Assign(K::Fast,true,EKeys::Gamepad_DPad_Up) || Draft.Assign(K::Forward,true,EKeys::Gamepad_DPad_Down)) return false;
	Draft.Assign(K::Character,true,EKeys::Gamepad_RightThumbstick);
	Draft.Assign(K::Forward,false,EKeys::C);
	Draft.Assign(K::Camera,false,EKeys::SpaceBar);
	Draft.Assign(K::Lower,true,EKeys::Gamepad_DPad_Down);
	Draft.Mouse=1.5f;
	Draft.bInvert=true;
	FConfigFile Scratch;
	Draft.Write(Scratch);
	Scratch.SetString(TSAVBlockingConfig::Section,TEXT("KeyRecord"),TEXT("Escape"));
	Scratch.SetFloat(TSAVBlockingConfig::Section,TEXT("Walk"),-5.f);
	FTSAVBlockingBindings Restored;
	Restored.Read(Scratch);
	return Restored.Hint(K::Camera)==TEXT("Space / L3") && Restored.Hint(K::Character)==TEXT("W / R3") &&
		Restored.Key(K::Forward)==EKeys::C && Restored.Pad(K::Lower)==EKeys::Gamepad_DPad_Down &&
		Restored.Key(K::Record)==EKeys::R && Restored.Mouse==1.5f && Restored.Walk==.25f && Restored.bInvert;
}
#endif
