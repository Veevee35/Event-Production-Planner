// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/SlateTypes.h"

namespace TSAVDialog
{
	// Shared by native UMG controls and Slate tool windows. Use white labels
	// with these fills. Live swatches and program/preview keep their own tint.
	inline const FLinearColor Surface(.051f, .078f, .119f);
	inline const FLinearColor Action(.008f, .166f, .276f);
	inline const FLinearColor Danger(.266f, .042f, .054f);
	inline const FLinearColor Accent(.105f, .684f, .942f);
	inline const FLinearColor Panel(.014f, .023f, .039f, .985f);
	inline const FLinearColor Chrome(.008f, .014f, .025f, .99f);
	inline const FLinearColor Label(.889f, .935f, 1.f);
	inline const FLinearColor Muted(.452f, .56f, .69f);

	inline const FButtonStyle* ButtonStyle()
	{
		static const FButtonStyle Style = FButtonStyle()
			.SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, 5.f))
			.SetHovered(FSlateRoundedBoxBrush(FLinearColor(1.36f, 1.36f, 1.36f), 5.f, FLinearColor(.27f,.72f,1.f,.58f), 1.f))
			.SetPressed(FSlateRoundedBoxBrush(FLinearColor(.70f,.70f,.70f), 5.f, Accent, 1.f))
			.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
		return &Style;
	}
}
