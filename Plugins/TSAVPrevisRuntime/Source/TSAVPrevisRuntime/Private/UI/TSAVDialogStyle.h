// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"

namespace TSAVDialog
{
	// Linear colors. Reserve orange for the presentation action and warnings.
	inline const FLinearColor Chrome(.006f, .010f, .019f, .995f);
	inline const FLinearColor Panel(.012f, .020f, .035f, .99f);
	inline const FLinearColor RowFill(.021f, .034f, .055f);
	inline const FLinearColor Surface(.039f, .063f, .097f);
	inline const FLinearColor EdgeColor(.086f, .13f, .194f);
	inline const FLinearColor Action(.009f, .143f, .305f);
	inline const FLinearColor Danger(.266f, .035f, .048f);
	inline const FLinearColor Accent(.148f, .648f, 1.f);
	inline const FLinearColor WarmAccent(1.f, .405f, .072f);
	inline const FLinearColor Label(.913f, .95f, 1.f);
	inline const FLinearColor Muted(.456f, .565f, .712f);
	inline constexpr float ControlRadius = 5.f;

	// Tintable by both UMG and Slate. Do not replace the automatic disabled
	// effect: it also dims child labels, swatches and custom icons.
	inline const FButtonStyle* ButtonStyle()
	{
		static const FButtonStyle Style = FButtonStyle()
			.SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, ControlRadius, FLinearColor(.76f,.86f,1.f,.105f), 1.f))
			.SetHovered(FSlateRoundedBoxBrush(FLinearColor(1.38f,1.38f,1.38f), ControlRadius, FLinearColor(.27f,.72f,1.f,.74f), 1.f))
			.SetPressed(FSlateRoundedBoxBrush(FLinearColor(.68f,.68f,.68f), ControlRadius, Accent, 1.f))
			.SetNormalForeground(Label).SetHoveredForeground(FLinearColor::White)
			.SetPressedForeground(Label).SetDisabledForeground(Muted)
			.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
		return &Style;
	}

	// For text-only Slate commands without a separate color attribute. The
	// extra inset combines with SButton's 4 x 2 default content padding.
	inline const FButtonStyle* CommandStyle()
	{
		static const FButtonStyle Style = FButtonStyle(*ButtonStyle())
			.SetNormal(FSlateRoundedBoxBrush(Surface, ControlRadius, EdgeColor, 1.f))
			.SetHovered(FSlateRoundedBoxBrush(FLinearColor(.063f,.104f,.165f), ControlRadius, Accent, 1.f))
			.SetPressed(FSlateRoundedBoxBrush(Action, ControlRadius, Accent, 1.f))
			.SetNormalPadding(FMargin(3,4)).SetPressedPadding(FMargin(3,4));
		return &Style;
	}

	inline const FTextBlockStyle* CaptionStyle()
	{
		static const FTextBlockStyle Style = FTextBlockStyle(FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("ButtonText"))
			.SetFont(FCoreStyle::GetDefaultFontStyle("Bold",10))
			.SetColorAndOpacity(FSlateColor::UseForeground());
		return &Style;
	}

	inline const FComboButtonStyle* ComboStyle()
	{
		static const FComboButtonStyle Style = FComboButtonStyle(FAppStyle::Get().GetWidgetStyle<FComboButtonStyle>("ComboButton"))
			.SetButtonStyle(FButtonStyle(*CommandStyle()).SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0)))
			.SetMenuBorderBrush(FSlateRoundedBoxBrush(Panel, 7.f, EdgeColor, 1.f))
			.SetMenuBorderPadding(FMargin(5))
			.SetDownArrowPadding(FMargin(5,0,0,0))
			.SetDownArrowAlignment(VAlign_Center);
		return &Style;
	}

	inline const FComboBoxStyle* ComboBoxStyle()
	{
		static const FComboBoxStyle Style = FComboBoxStyle(FAppStyle::Get().GetWidgetStyle<FComboBoxStyle>("ComboBox"))
			.SetComboButtonStyle(*ComboStyle()).SetContentPadding(FMargin(8,6)).SetMenuRowPadding(FMargin(8,5));
		return &Style;
	}

	inline const FTableRowStyle* ItemStyle()
	{
		static const FTableRowStyle Style = FTableRowStyle(FAppStyle::Get().GetWidgetStyle<FTableRowStyle>("ComboBox.Row"))
			.SetTextColor(Label).SetSelectedTextColor(FLinearColor::White)
			.SetEvenRowBackgroundBrush(FSlateRoundedBoxBrush(Panel, ControlRadius))
			.SetOddRowBackgroundBrush(FSlateRoundedBoxBrush(Panel, ControlRadius))
			.SetEvenRowBackgroundHoveredBrush(FSlateRoundedBoxBrush(Surface, ControlRadius))
			.SetOddRowBackgroundHoveredBrush(FSlateRoundedBoxBrush(Surface, ControlRadius))
			.SetActiveBrush(FSlateRoundedBoxBrush(Action, ControlRadius))
			.SetInactiveBrush(FSlateRoundedBoxBrush(Action, ControlRadius))
			.SetActiveHoveredBrush(FSlateRoundedBoxBrush(Action, ControlRadius, Accent, 1.f))
			.SetInactiveHoveredBrush(FSlateRoundedBoxBrush(Action, ControlRadius, Accent, 1.f));
		return &Style;
	}

	inline const FEditableTextBoxStyle* FieldStyle()
	{
		static const FEditableTextBoxStyle Style = FEditableTextBoxStyle(FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox"))
			.SetBackgroundColor(FLinearColor::White)
			.SetBackgroundImageNormal(FSlateRoundedBoxBrush(Chrome, ControlRadius, EdgeColor, 1.f))
			.SetBackgroundImageHovered(FSlateRoundedBoxBrush(Chrome, ControlRadius, Muted, 1.f))
			.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Chrome, ControlRadius, Accent, 1.f))
			.SetBackgroundImageReadOnly(FSlateRoundedBoxBrush(RowFill, ControlRadius))
			.SetForegroundColor(Label).SetFocusedForegroundColor(FLinearColor::White)
			.SetReadOnlyForegroundColor(Muted).SetPadding(FMargin(8,6));
		return &Style;
	}

	// Leave enough vertical space for the small channel rows and fader strips.
	inline const FEditableTextBoxStyle* NumericStyle()
	{
		static const FEditableTextBoxStyle Style = FEditableTextBoxStyle(*FieldStyle()).SetPadding(FMargin(6,3));
		return &Style;
	}
}
