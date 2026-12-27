// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

// Local to a single Blocking session. No global input remapping or extra Slate events.
class FTSAVBlockingPad
{
public:
	void Poll();
	void PollCamera(int32 Slot,float Dead);
	bool Centered() const {return Connected() && Neutral[Active]>=3;}
	void Reset() { *this=FTSAVBlockingPad(); }
	bool Connected() const { return Active!=INDEX_NONE; }
	FString DeviceName() const;
	bool Down(const FKey& Button) const;
	bool Pressed(const FKey& Button) const;
	float Axis(const FKey& Key) const;
#if !UE_BUILD_SHIPPING
	static bool Verify();
	/** An isolated sample for unattended camera desk tests. Does not poll or inject OS inputs. */
	void ReviewCameraSample(int32 Slot,float RX,bool bAccept);
#endif

private:
	struct FSample
	{
		uint16 Buttons=0;
		float LX=0,LY=0,RX=0,RY=0,LT=0,RT=0;
		bool bPresent=false;
		bool Moving() const;
	};
	static constexpr int32 Slots=4;
	FSample Previous[Slots];
	int32 Active=INDEX_NONE;
	uint16 Edges=0;
	double NextScan=0;
	uint8 Neutral[Slots]{};
	int32 CameraSlot=INDEX_NONE;
	void Read(FSample (&Samples)[Slots]);
	void UpdateCamera(const FSample (&Samples)[Slots],int32 Slot,float Dead);
	void Update(const FSample (&Samples)[Slots]);
};
