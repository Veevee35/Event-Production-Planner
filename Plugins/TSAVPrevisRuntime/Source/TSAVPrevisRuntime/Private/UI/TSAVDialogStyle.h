// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/SlateTypes.h"

namespace TSAVDialog
{
	inline const FButtonStyle* ButtonStyle()
	{
		static const FButtonStyle Style = FButtonStyle()
			.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.9f, 0.9f, 0.9f), 5.f))
			.SetHovered(FSlateRoundedBoxBrush(FLinearColor(1.28f, 1.28f, 1.28f), 5.f))
			.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.74f, 0.74f, 0.74f), 5.f))
			.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0, 1, 0, 0));
		return &Style;
	}
}
