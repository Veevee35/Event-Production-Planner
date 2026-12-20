// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

/** The transport stores periods in seconds. One chase step or wave cycle is one beat. */
struct FTSAVTapTempo
{
	static constexpr float MaxBPM=2500.f;
	static constexpr float MinSeconds=60.f/MaxBPM;
	static float BPM(float Seconds) { return 60.f/FMath::Max(Seconds,MinSeconds); }
	static float Period(float BPMValue) { return 60.f/FMath::Clamp(BPMValue,1.f,MaxBPM); }
	void Reset() { Times.Reset(); Beat=0; }
	int32 CurrentBeat() const { return Beat; }
	bool Waiting(double Now) const { return Times.Num()==1 && Now-Times.Last()<2.5; }

	// Return zero until the second tap. Average up to four beats and start
	// fresh after a pause. A deliberate tempo change should take effect quickly.
	float Tap(double Now)
	{
		if (!FMath::IsFinite(Now)) return 0.f;
		if (!Times.IsEmpty())
		{
			const double Gap=Now-Times.Last();
			if (Gap<0. || Gap>2.5) Reset();
			else if (Gap<.023) return 0.f;
			else if (Times.Num()>=2)
			{
				const double Prior=(Times.Last()-Times[0])/(Times.Num()-1);
				if (Gap<Prior*.70 || Gap>Prior*1.30)
				{
					const double Last=Times.Last();
					Times.Reset();
					Times.Add(Last);
				}
			}
		}
		if(!Times.IsEmpty()) ++Beat;
		Times.Add(Now);
		if (Times.Num()>5) Times.RemoveAt(0);
		if (Times.Num()<2) return 0.f;
		return FMath::Clamp(float(60.*(Times.Num()-1)/(Now-Times[0])),1.f,MaxBPM);
	}
private:
	int32 Beat=0;
	TArray<double,TInlineAllocator<6>> Times;
};
