// Copyright TSAV. All Rights Reserved.
#include "TSAVBlockingPad.h"

#include "Misc/App.h"
#if PLATFORM_WINDOWS
// Do not leak the Windows LoadImage macro into other files in a unity build.
#pragma push_macro("LoadImage")
#include "Windows/WindowsHWrapper.h"
THIRD_PARTY_INCLUDES_START
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Xinput.h>
#include "Windows/HideWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_END
#pragma pop_macro("LoadImage")
#endif

namespace TSAVBlockingInput
{
	static uint16 Mask(const FKey& Key)
	{
#if PLATFORM_WINDOWS
		if (Key==EKeys::Gamepad_FaceButton_Bottom) return XINPUT_GAMEPAD_A;
		if (Key==EKeys::Gamepad_FaceButton_Right) return XINPUT_GAMEPAD_B;
		if (Key==EKeys::Gamepad_FaceButton_Left) return XINPUT_GAMEPAD_X;
		if (Key==EKeys::Gamepad_FaceButton_Top) return XINPUT_GAMEPAD_Y;
		if (Key==EKeys::Gamepad_LeftThumbstick) return XINPUT_GAMEPAD_LEFT_THUMB;
		if (Key==EKeys::Gamepad_RightThumbstick) return XINPUT_GAMEPAD_RIGHT_THUMB;
		if (Key==EKeys::Gamepad_LeftShoulder) return XINPUT_GAMEPAD_LEFT_SHOULDER;
		if (Key==EKeys::Gamepad_RightShoulder) return XINPUT_GAMEPAD_RIGHT_SHOULDER;
		if (Key==EKeys::Gamepad_DPad_Left) return XINPUT_GAMEPAD_DPAD_LEFT;
		if (Key==EKeys::Gamepad_DPad_Right) return XINPUT_GAMEPAD_DPAD_RIGHT;
		if (Key==EKeys::Gamepad_DPad_Up) return XINPUT_GAMEPAD_DPAD_UP;
		if (Key==EKeys::Gamepad_DPad_Down) return XINPUT_GAMEPAD_DPAD_DOWN;
#endif
		return 0;
	}

	static float AxisValue(int16 Value)
	{
		return Value/(Value<0?32768.f:32767.f);
	}
}

bool FTSAVBlockingPad::FSample::Moving() const
{
	return LX*LX+LY*LY>.17f*.17f || RX*RX+RY*RY>.17f*.17f || LT>.12f || RT>.12f;
}

void FTSAVBlockingPad::Update(const FSample (&Samples)[Slots])
{
	// A receiver may appear on any slot, including behind a virtual controller.
	// Use one device at a time. Buttons held at connection/focus gain aren't presses.
	int32 First=INDEX_NONE,Gesture=INDEX_NONE;
	uint16 NewButtons[Slots]{};
	for (int32 I=0;I<Slots;++I)
	{
		const auto& Now=Samples[I];
		const auto& Old=Previous[I];
		if (Now.bPresent)
		{
			if (First==INDEX_NONE) First=I;
			if (Old.bPresent) NewButtons[I]=Now.Buttons & ~Old.Buttons;
			if (NewButtons[I] || (Now.Moving() && !Old.Moving())) Gesture=I;
		}
		Previous[I]=Now;
	}
	if (Gesture!=INDEX_NONE) Active=Gesture;
	else if (!Connected() || !Previous[Active].bPresent) Active=First;
	Edges=Connected()?NewButtons[Active]:0;
}

void FTSAVBlockingPad::Read(FSample (&Samples)[Slots])
{
#if PLATFORM_WINDOWS
	if (FApp::IsUnattended()) return;
	static_assert(Slots==XUSER_MAX_COUNT);
	const double Now=FPlatformTime::Seconds();
	const bool bScan=Now>=NextScan;
	if (bScan) NextScan=Now+.75;
	for (int32 I=0;I<Slots;++I)
	{
		// Failed XInput queries for absent devices can be expensive on the game thread.
		if (!bScan && !Previous[I].bPresent) continue;
		XINPUT_STATE State{};
		if (XInputGetState(I,&State)!=ERROR_SUCCESS) continue;
		const auto& G=State.Gamepad;
		using TSAVBlockingInput::AxisValue;
		Samples[I]={G.wButtons,AxisValue(G.sThumbLX),AxisValue(G.sThumbLY),
			AxisValue(G.sThumbRX),AxisValue(G.sThumbRY),G.bLeftTrigger/255.f,G.bRightTrigger/255.f,true};
	}
#endif
}

void FTSAVBlockingPad::Poll()
{
	FSample Samples[Slots]{};
	Read(Samples);
	Update(Samples);
}

void FTSAVBlockingPad::PollCamera(int32 Slot,float Dead)
{
	if(Slot!=CameraSlot)
	{
		Reset();
		CameraSlot=Slot;
	}
	FSample Samples[Slots]{};
	Read(Samples);
	UpdateCamera(Samples,Slot,Dead);
}

void FTSAVBlockingPad::UpdateCamera(const FSample (&Samples)[Slots],int32 Slot,float Dead)
{
	// A wireless receiver can reconnect on a new index or briefly report a
	// held stick. Require three neutral samples from that exact slot first.
	auto AtRest=[Dead](const FSample& S)
	{
		return FMath::Abs(S.RX)<=Dead && FMath::Abs(S.RY)<=Dead &&
			FMath::Abs(S.LX)<=Dead && FMath::Abs(S.LY)<=Dead && S.LT<=.07f && S.RT<=.07f;
	};
	int32 First=INDEX_NONE,Idle=INDEX_NONE,Gesture=INDEX_NONE;
	uint16 Presses[Slots]{};
	for(int32 I=0;I<Slots;++I)
	{
		const auto& S=Samples[I];
		const auto& Old=Previous[I];
		if(!S.bPresent) Neutral[I]=0;
		else if(Neutral[I]<3) Neutral[I]=AtRest(S)?Neutral[I]+1:0;
		if(S.bPresent && (Slot==INDEX_NONE || Slot==I))
		{
			if(First==INDEX_NONE)First=I;
			if(Neutral[I]>=3)
			{
				if(Old.bPresent) Presses[I]=S.Buttons & ~Old.Buttons;
				if(Idle==INDEX_NONE)Idle=I;
				if(Old.bPresent && (Presses[I] || (AtRest(Old) && !AtRest(S))))Gesture=I;
			}
		}
		Previous[I]=S;
	}
	if(Slot!=INDEX_NONE)Active=First;
	else if(Gesture!=INDEX_NONE && (!Centered() || AtRest(Previous[Active])))Active=Gesture;
	else if(!Centered())Active=Idle!=INDEX_NONE?Idle:First;
	Edges=Centered()?Presses[Active]:0;
}

FString FTSAVBlockingPad::DeviceName() const
{
	return Connected()?FString::Printf(TEXT("XInput %d"),Active+1):TEXT("No XInput");
}

bool FTSAVBlockingPad::Down(const FKey& Key) const
{
	return Connected() && (Previous[Active].Buttons & TSAVBlockingInput::Mask(Key))!=0;
}

bool FTSAVBlockingPad::Pressed(const FKey& Key) const
{
	return (Edges & TSAVBlockingInput::Mask(Key))!=0;
}

float FTSAVBlockingPad::Axis(const FKey& Key) const
{
	if (!Connected()) return 0;
	const auto& S=Previous[Active];
	if (Key==EKeys::Gamepad_LeftX) return S.LX;
	if (Key==EKeys::Gamepad_LeftY) return S.LY;
	if (Key==EKeys::Gamepad_RightX) return S.RX;
	if (Key==EKeys::Gamepad_RightY) return S.RY;
	if (Key==EKeys::Gamepad_LeftTriggerAxis) return S.LT;
	if (Key==EKeys::Gamepad_RightTriggerAxis) return S.RT;
	return 0;
}

#if !UE_BUILD_SHIPPING
void FTSAVBlockingPad::ReviewCameraSample(int32 Slot,float RX,bool bAccept)
{
	check(FApp::IsUnattended() && Slot>=0 && Slot<Slots);
	FSample Samples[Slots]{};
	auto& Sample=Samples[Slot];
	Sample.bPresent=true;
	Sample.RX=RX;
	if (bAccept) Sample.Buttons=TSAVBlockingInput::Mask(EKeys::Gamepad_FaceButton_Bottom);
	UpdateCamera(Samples,Slot,.24f);
}

bool FTSAVBlockingPad::Verify()
{
#if PLATFORM_WINDOWS
	FTSAVBlockingPad Test;
	FSample Samples[Slots];
	Samples[0].bPresent=true;
	Test.Update(Samples);
	Samples[3].bPresent=true;
	Samples[3].Buttons=XINPUT_GAMEPAD_A;
	Test.Update(Samples);
	if (Test.Active!=0 || Test.Pressed(EKeys::Gamepad_FaceButton_Bottom)) return false;
	using TSAVBlockingInput::AxisValue;
	Samples[3]={0,AxisValue(-32768),AxisValue(32767),.25f,-.6f,.75f,1.f,true};
	Test.Update(Samples);
	if (Test.Active!=3 || Test.Axis(EKeys::Gamepad_LeftX)!=-1.f || Test.Axis(EKeys::Gamepad_LeftY)!=1.f ||
		Test.Axis(EKeys::Gamepad_RightX)!=.25f || Test.Axis(EKeys::Gamepad_RightY)!=-.6f ||
		Test.Axis(EKeys::Gamepad_LeftTriggerAxis)!=.75f || Test.Axis(EKeys::Gamepad_RightTriggerAxis)!=1.f) return false;
	if (TSAVBlockingInput::Mask(EKeys::Gamepad_LeftThumbstick)!=XINPUT_GAMEPAD_LEFT_THUMB ||
		TSAVBlockingInput::Mask(EKeys::Gamepad_RightThumbstick)!=XINPUT_GAMEPAD_RIGHT_THUMB) return false;
	for (auto Key : {EKeys::Gamepad_FaceButton_Bottom,EKeys::Gamepad_FaceButton_Right,EKeys::Gamepad_FaceButton_Left,
		EKeys::Gamepad_FaceButton_Top,EKeys::Gamepad_LeftThumbstick,EKeys::Gamepad_RightThumbstick,EKeys::Gamepad_LeftShoulder,
		EKeys::Gamepad_RightShoulder,EKeys::Gamepad_DPad_Left,EKeys::Gamepad_DPad_Right,
		EKeys::Gamepad_DPad_Up,EKeys::Gamepad_DPad_Down})
	{
		Samples[3].Buttons=TSAVBlockingInput::Mask(Key);
		Test.Update(Samples);
		if (!Test.Pressed(Key) || !Test.Down(Key)) return false;
		Test.Update(Samples);
		if (Test.Pressed(Key) || !Test.Down(Key)) return false;
	}
	Samples[3]={};
	Test.Update(Samples);
	if (Test.Active!=0 || Test.Axis(EKeys::Gamepad_LeftX)!=0 || Test.Down(EKeys::Gamepad_DPad_Down)) return false;
	Test.Reset();
	if (Test.Connected()) return false;
	// A second slot pinned hard right must not hijack the working pad.
	Samples[1].bPresent=true;
	Samples[1].RX=1.f;
	for(int32 I=0;I<4;++I)Test.UpdateCamera(Samples,INDEX_NONE,.24f);
	if(!Test.Centered() || Test.Active!=0)return false;
	Test.UpdateCamera(Samples,1,.24f);
	if(Test.Active!=1 || Test.Centered())return false;
	Samples[1].RX=.05f;
	for(int32 I=0;I<3;++I)Test.UpdateCamera(Samples,1,.24f);
	if(!Test.Centered())return false;
	Samples[1].bPresent=false;
	Test.UpdateCamera(Samples,1,.24f);
	if(Test.Connected())return false;
	Samples[1].bPresent=true;
	Samples[1].RX=.8f;
	Test.UpdateCamera(Samples,1,.24f);
	if(Test.Centered())return false;
	Samples[1].RX=0;
	for(int32 I=0;I<3;++I)Test.UpdateCamera(Samples,INDEX_NONE,.24f);
	Samples[1].RX=.8f;
	Test.UpdateCamera(Samples,INDEX_NONE,.24f);
	if(!Test.Centered() || Test.Active!=1)return false;
	Samples[1].Buttons=XINPUT_GAMEPAD_RIGHT_THUMB;
	Test.UpdateCamera(Samples,INDEX_NONE,.24f);
	if(!Test.Pressed(EKeys::Gamepad_RightThumbstick))return false;
	Test.UpdateCamera(Samples,INDEX_NONE,.24f);
	if(Test.Pressed(EKeys::Gamepad_RightThumbstick))return false;
	for (const auto& Key:{EKeys::Gamepad_DPad_Up,EKeys::Gamepad_DPad_Down,EKeys::Gamepad_LeftShoulder,EKeys::Gamepad_RightShoulder})
	{
		Samples[1].Buttons=TSAVBlockingInput::Mask(Key);
		Test.UpdateCamera(Samples,1,.24f);
		if (!Test.Pressed(Key)) return false;
		Test.UpdateCamera(Samples,1,.24f);
		if (Test.Pressed(Key)) return false;
	}
#endif
	return true;
}
#endif
