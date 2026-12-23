// Copyright TSAV. All Rights Reserved.
#pragma once
#include "TSAVDMXFixture.h"

// A portable optical setup for an existing definition. No patch addresses,
// scene state, network settings, filesystem references or arbitrary properties.
struct FTSAVFixturePreset
{
	FString Definition, Mode;
	TArray<FTSAVCustomGobo> Wheel;
	TArray<FLinearColor> Colors;
	FLinearColor Gain=FLinearColor::White;
	TArray<float> Channels;
	static FTSAVFixturePreset Capture(const ATSAVDMXFixture& Fixture);
	void Apply(ATSAVDMXFixture& Fixture) const;
	static bool Save(const FString& Path,const TArray<ATSAVDMXFixture*>& Lights,FString& Error);
	static bool Load(const FString& Path,TArray<TSharedPtr<FTSAVFixturePreset>>& Presets,FString& Error);
	static bool Choose(FString& Path,bool bSVG,bool bSave,FString& Error);
	static bool ReadSVG(const FString& Path,FString& SVG,FString& Error);
#if !UE_BUILD_SHIPPING
	static bool Review(ATSAVDMXFixture& Fixture);
#endif
};
