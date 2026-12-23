// Copyright TSAV. All Rights Reserved.
#pragma once
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SSlider.h"

/** Finish a pending numeric edit before the panel snapshots the selection.
 *  A late focus-loss commit would otherwise overwrite the new fader levels.
 */
class STSAVLightFader final : public SSlider
{
	static void FinishEntry()
	{
		auto& Slate=FSlateApplication::Get();
		const auto Focused=Slate.GetKeyboardFocusedWidget();
		if(!Focused)return;
		const FName Type=Focused->GetType();
		if(Type==TEXT("SEditableText") || Type==TEXT("SEditableTextBox") ||
			Type==TEXT("SSlider") || Type==TEXT("STSAVLightFader"))
			Slate.ClearKeyboardFocus(EFocusCause::Mouse);
	}
protected:
	virtual void CommitValue(float NewValue) override
	{
		// Several pointer samples can arrive between paints. Compare with
		// the previous sample so a fast reversal to center is not lost.
		GetValueAttribute().UpdateValue();
		SSlider::CommitValue(NewValue);
	}
public:
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override
	{
		if(Event.GetEffectingButton()==EKeys::LeftMouseButton && !IsLocked())FinishEntry();
		return SSlider::OnMouseButtonDown(Geometry,Event);
	}
	virtual FReply OnTouchStarted(const FGeometry& Geometry,const FPointerEvent& Event) override
	{
		if(!IsLocked())FinishEntry();
		return SSlider::OnTouchStarted(Geometry,Event);
	}
	virtual FReply OnTouchEnded(const FGeometry& Geometry,const FPointerEvent& Event) override
	{
		// UE releases the touch gesture before committing the final position.
		// Sample it with the original offsets while the edit is still active.
		if(HasMouseCaptureByUser(Event.GetUserIndex(),Event.GetPointerIndex()))
			CommitValue(PositionToValue(Geometry,Event.GetScreenSpacePosition()));
		return SSlider::OnTouchEnded(Geometry,Event);
	}
};
