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

	// Menu labels stay quiet until focused or opened. All other commands
	// keep their visible button surface so they read as actions.
	inline void Menu(UButton& Control, bool bOpen)
	{
		const auto MakeStyle=[](const FLinearColor& Fill)
		{
			return FButtonStyle(*TSAVDialog::ButtonStyle())
				.SetNormal(FSlateRoundedBoxBrush(Fill, TSAVDialog::ControlRadius))
				.SetHovered(FSlateRoundedBoxBrush(TSAVDialog::Surface, TSAVDialog::ControlRadius, TSAVDialog::EdgeColor, 1.f))
				.SetPressed(FSlateRoundedBoxBrush(TSAVDialog::Action, TSAVDialog::ControlRadius));
		};
		static const FButtonStyle Closed=MakeStyle(FLinearColor::Transparent);
		static const FButtonStyle Opened=MakeStyle(TSAVDialog::Action);
		Control.SetBackgroundColor(FLinearColor::White);
		Control.SetStyle(bOpen ? Opened : Closed);
	}

	inline void Combo(UComboBoxString& Control)
	{
		Control.SetWidgetStyle(*TSAVDialog::ComboBoxStyle());
		Control.SetItemStyle(*TSAVDialog::ItemStyle());
		Control.SetContentPadding(FMargin(8,6));
	}

	inline void Field(UEditableTextBox& Control, int32 FontSize = 11)
	{
		FEditableTextBoxStyle Style = *TSAVDialog::FieldStyle();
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
