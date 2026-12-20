// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class ATSAVDMXFixture;

namespace TSAVArtChannels
{
	// Slots is a complete 512-byte universe, without a DMX start code.
	// A failed write leaves every slot untouched.
	bool Write(ATSAVDMXFixture& Fixture, TArray<uint8>& Slots, bool bBlackout, FString& Error);
	bool SelfTest(FString& Error);
}
