// Copyright TSAV. All Rights Reserved.
#pragma once

namespace TSAVPreview
{
	// Use a fixed reference for a lit stage. Camera gain and iris stay relative
	// to this baseline, so a blackout never causes auto-exposure to brighten.
	inline constexpr float StageExposureEV = -5.0f;
}
