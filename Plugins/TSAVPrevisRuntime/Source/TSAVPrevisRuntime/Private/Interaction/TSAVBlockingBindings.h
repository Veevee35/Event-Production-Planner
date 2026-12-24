// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

enum class ETSAVBlockingKey : uint8
{
	Forward, Back, Left, Right, Lower, Raise, Fast, Camera, Character, Record, Discard, Rewind, Exit, Count
};

// The settings panel edits a copy. Live Blocking only sees applied values.
struct FTSAVBlockingBindings
{
	FTSAVBlockingBindings();
	static const FTSAVBlockingBindings& Get();
	void Save() const;

	float Mouse=1.f, Stick=1.f, Fly=1.f, Walk=1.f;
	bool bInvert=false;

	FKey Key(ETSAVBlockingKey Action) const { return Keys[int32(Action)]; }
	FKey Pad(ETSAVBlockingKey Action) const { return Buttons[int32(Action)]; }
	FString Hint(ETSAVBlockingKey Action) const;
	static FString Label(const FKey& Input);
	static const TArray<FKey>& Options(bool bPad);
	static bool Editable(ETSAVBlockingKey Action,bool bPad);
	bool Assign(ETSAVBlockingKey Action,bool bPad,const FKey& Input);
	void ResetKeys();

#if !UE_BUILD_SHIPPING
	static bool Verify();
#endif

private:
	static constexpr int32 Count=int32(ETSAVBlockingKey::Count);
	FKey Keys[Count], Buttons[Count];
	static FTSAVBlockingBindings& Current();
	void Read(const FConfigFile& File);
	void Write(FConfigFile& File) const;
};
