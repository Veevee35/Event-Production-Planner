// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class UTexture2D;

/** Static SVG geometry only. Source is embedded in shows, no paths are resolved. */
namespace TSAVGobo
{
	inline constexpr int32 Size = 2048;
	inline constexpr int32 MaxBytes = 1024 * 1024;
	TSAVLEDTOOLS_API bool Validate(const FString& SVG, FString& Error);
	TSAVLEDTOOLS_API bool Rasterize(const FString& SVG, TArray<uint8>& Gray, FString& Error);
	/** Shared game-thread texture. Keep a UPROPERTY reference while in use. */
	UTexture2D* GetMask(const FString& SVG);
}
