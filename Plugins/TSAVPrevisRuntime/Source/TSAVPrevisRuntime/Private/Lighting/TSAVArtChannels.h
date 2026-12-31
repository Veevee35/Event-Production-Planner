// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class ATSAVDMXFixture;
class UDMXEntityFixturePatch;
struct FTSAVDMXFixtureDefinition;

namespace TSAVArtChannels
{
	// Slots is a complete 512-byte universe, without a DMX start code.
	// A failed write leaves every slot untouched.
	bool Write(ATSAVDMXFixture& Fixture, TArray<uint8>& Slots, bool bBlackout, FString& Error);
	// The template review is advisory. Output always checks the current patch.
	FString CatalogWarning(const FTSAVDMXFixtureDefinition& Definition);
	FString ProfileProblem(const FTSAVDMXFixtureDefinition& Definition, const UDMXEntityFixturePatch* Patch);
	FString PreviewReason(const FTSAVDMXFixtureDefinition& Definition, ATSAVDMXFixture& Fixture);
	bool SelfTest(FString& Error);
}
