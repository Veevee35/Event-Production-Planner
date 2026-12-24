// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

/** One local file, scheduled and serviced on the game thread by the show transport. */
class FTSAVTimelineAudio final
{
public:
	FTSAVTimelineAudio();
	~FTSAVTimelineAudio();
	static bool Probe(const FString& Path,double& Duration,FString& Error);
	bool Open(const FString& Path,FString& Error);
	bool Play(double OffsetSeconds,float Volume,FString& Error);
	void Stop();
	void SetVolume(float Volume);
	void Tick();
	/** Source seconds at the output voice, or -1 if the clip is no longer playing. */
	double Position() const;
#if !UE_BUILD_SHIPPING
	static bool VerifySilentPlayback(const FString& Path,FString& Error);
#endif
private:
	struct FImpl;
	TUniquePtr<FImpl> State;
};
