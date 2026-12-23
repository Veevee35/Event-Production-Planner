// Copyright TSAV. All Rights Reserved.
#pragma once

#include "TSAVDialogStyle.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"

namespace TSAVPanel
{
	// Apply after assigning the content so the UMG slot owns the inset.
	inline void Button(UButton& Control, const FLinearColor& Fill = TSAVDialog::Surface,
		FMargin Padding = FMargin(8,6), EHorizontalAlignment Alignment = HAlign_Center)
	{
		Control.SetStyle(*TSAVDialog::ButtonStyle());
		Control.SetBackgroundColor(Fill);
		if (auto* Slot = Cast<UButtonSlot>(Control.GetContentSlot()))
		{
			Slot->SetHorizontalAlignment(Alignment);
			Slot->SetVerticalAlignment(VAlign_Center);
			Slot->SetPadding(Padding);
		}
	}

	inline void Combo(UComboBoxString& Control)
	{
		FComboBoxStyle Style = Control.GetWidgetStyle();
		auto& ButtonStyle = Style.ComboButtonStyle.ButtonStyle;
		ButtonStyle.SetNormal(FSlateRoundedBoxBrush(TSAVDialog::Surface, 5.f))
			.SetHovered(FSlateRoundedBoxBrush(FLinearColor(.075f,.113f,.18f), 5.f, TSAVDialog::Accent, 1.f))
			.SetPressed(FSlateRoundedBoxBrush(TSAVDialog::Action, 5.f));
		Control.SetWidgetStyle(Style);
		Control.SetContentPadding(FMargin(8,5));
	}

	inline void Field(UEditableTextBox& Control, int32 FontSize = 11)
	{
		const FLinearColor Fill(.006f,.011f,.021f);
		FEditableTextBoxStyle Style = Control.GetWidgetStyle();
		Style.SetBackgroundColor(FLinearColor::White)
			.SetBackgroundImageNormal(FSlateRoundedBoxBrush(Fill, 5.f, TSAVDialog::Surface, 1.f))
			.SetBackgroundImageHovered(FSlateRoundedBoxBrush(Fill, 5.f, FLinearColor(.13f,.23f,.34f), 1.f))
			.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Fill, 5.f, TSAVDialog::Accent, 1.f))
			.SetForegroundColor(TSAVDialog::Label).SetFocusedForegroundColor(FLinearColor::White)
			.SetPadding(FMargin(8,6));
		Style.TextStyle.Font.Size = FontSize;
		Control.SetWidgetStyle(Style);
	}

	inline void Scroll(UScrollBox& Control)
	{
		FScrollBarStyle Bar = Control.GetWidgetBarStyle();
		Bar.SetNormalThumbImage(FSlateRoundedBoxBrush(FLinearColor(.12f,.19f,.28f), 3.f))
			.SetHoveredThumbImage(FSlateRoundedBoxBrush(TSAVDialog::Muted, 3.f))
			.SetDraggedThumbImage(FSlateRoundedBoxBrush(TSAVDialog::Accent, 3.f));
		Control.SetWidgetBarStyle(Bar);
		Control.SetScrollbarThickness(FVector2D(6,6));
		Control.SetScrollbarPadding(FMargin(5,0,0,0));
	}
}
