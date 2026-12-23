// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

/** A mixed fader rests at the center. Both limits remain reachable even
 *  when the first fixture is already at an end stop. Always sample the
 *  values from mouse-down so reversing the drag restores the original fan.
 */
struct FTSAVFader
{
	static constexpr float Center = .5f;
	static constexpr float Tolerance = .0001f;
	static float Offset(float Position) { return (Position - Center) * 2.f; }

	void Reset(int32 Count = 0)
	{
		Starts.Init(-1.f,Count);
		First = -1.f;
		bMixed = false;
		Position = Center;
	}
	void Include(int32 Index,float Normalized)
	{
		const float Value = FMath::Clamp(Normalized,0.f,1.f);
		Starts[Index] = Value;
		if (First < 0.f) First = Value;
		else if (!FMath::IsNearlyEqual(Value,First,Tolerance)) bMixed = true;
	}
	bool Includes(int32 Index) const { return Starts.IsValidIndex(Index) && Starts[Index] >= 0.f; }
	float At(int32 Index) const
	{
		return bMixed ? FMath::Clamp(Starts[Index] + Offset(Position),0.f,1.f) : Position;
	}
	bool bMixed = false;
	float Position = Center;

private:
	float First = -1.f;
	TArray<float> Starts;
};
