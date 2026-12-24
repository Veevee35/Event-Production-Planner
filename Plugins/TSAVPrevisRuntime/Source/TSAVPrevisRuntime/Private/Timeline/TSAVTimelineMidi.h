// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

struct FTSAVMidiMessage
{
	uint8 Status=0, Data1=0, Data2=0;
	double Timecode=-1; // Seconds, only for complete quarter-frame (F1) or locate (F0) messages.
};

/** Game-thread endpoint for an explicitly armed input and output. Never opens ports on construction. */
class FTSAVTimelineMidi
{
public:
	FTSAVTimelineMidi();
	~FTSAVTimelineMidi();

	static TArray<FString> Inputs();
	static TArray<FString> Outputs();
	bool OpenInput(const FString& Name,FString& Error);
	bool OpenOutput(const FString& Name,FString& Error);
	void CloseInput();
	void CloseOutput();
	bool IsInputOpen() const;
	bool IsOutputOpen() const;
	bool Send(uint8 Status,uint8 Data1,uint8 Data2,FString& Error);
	void ReleaseNotes();
	void Drain(TArray<FTSAVMidiMessage>& Messages);
	const FString& LastError() const { return Issue; }
#if !UE_BUILD_SHIPPING
	static bool VerifyDecoder();
#endif
private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
	FString Issue;
};
