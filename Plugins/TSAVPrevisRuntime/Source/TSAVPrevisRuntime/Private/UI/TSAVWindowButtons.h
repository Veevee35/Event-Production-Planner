// Copyright TSAV. All Rights Reserved.
#pragma once

#include "TSAVDialogStyle.h"
#include "Engine/GameViewportClient.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SWindow.h"

namespace TSAVWindow
{
	enum class EAction { Minimize, Maximize, Restore, Close };

	// Draw the marks in Slate units so all three scale together on high-DPI displays.
	class SGlyph final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SGlyph) {}
			SLATE_ATTRIBUTE(EAction, Action)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Action = Args._Action;
			SetVisibility(EVisibility::HitTestInvisible);
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(12,12); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
			FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool) const override
		{
			auto Draw = [&](TArray<FVector2f> Points)
			{
				FSlateDrawElement::MakeLines(Out,Layer,Geometry.ToPaintGeometry(),MoveTemp(Points),
					ESlateDrawEffect::None,TSAVDialog::Label * Style.GetColorAndOpacityTint(),true,1.3f);
			};
			switch (Action.Get())
			{
			case EAction::Minimize: Draw({{1,6},{11,6}}); break;
			case EAction::Maximize: Draw({{1,1},{11,1},{11,11},{1,11},{1,1}}); break;
			case EAction::Restore:
				Draw({{1,4},{8,4},{8,11},{1,11},{1,4}});
				Draw({{4,4},{4,1},{11,1},{11,8},{8,8}});
				break;
			case EAction::Close: Draw({{1,1},{11,11}}); Draw({{1,11},{11,1}}); break;
			}
			return Layer;
		}
	private:
		TAttribute<EAction> Action;
	};

	// Always target the 3D viewport, even if a detached tool has keyboard focus.
	inline TSharedRef<SWidget> Buttons(TWeakObjectPtr<UGameViewportClient> Viewport, FSimpleDelegate Close)
	{
		auto Window = [Viewport]() { return Viewport.IsValid() ? Viewport->GetWindow() : nullptr; };
		static const auto Style = FButtonStyle()
			.SetNormal(FSlateRoundedBoxBrush(FLinearColor::Transparent,4.f))
			.SetHovered(FSlateRoundedBoxBrush(TSAVDialog::Surface,4.f))
			.SetPressed(FSlateRoundedBoxBrush(TSAVDialog::Action,4.f))
			.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
		static const auto CloseStyle = FButtonStyle(Style)
			.SetHovered(FSlateRoundedBoxBrush(FLinearColor(.67f,.025f,.035f),4.f))
			.SetPressed(FSlateRoundedBoxBrush(TSAVDialog::Danger,4.f));

		auto Row = SNew(SHorizontalBox);
		for (auto Kind : {EAction::Minimize, EAction::Maximize, EAction::Close})
		{
			auto Current = [Kind,Window]()
			{
				if (Kind == EAction::Maximize)
					if (auto W = Window(); W && W->GetNativeWindow() &&
						(W->IsWindowMaximized() || W->GetWindowMode() != EWindowMode::Windowed))
						return EAction::Restore;
				return Kind;
			};
			auto Label = [Current]()
			{
				switch (Current())
				{
				case EAction::Minimize: return FText::FromString(TEXT("Minimize"));
				case EAction::Maximize: return FText::FromString(TEXT("Maximize"));
				case EAction::Restore: return FText::FromString(TEXT("Restore down"));
				default: return FText::FromString(TEXT("Close"));
				}
			};
			Row->AddSlot().AutoWidth()
			[
				SNew(SButton).IsFocusable(false).ContentPadding(FMargin(14,9))
				.ButtonStyle(Kind == EAction::Close ? &CloseStyle : &Style)
				.ToolTipText_Lambda(Label).AccessibleText_Lambda(Label)
				.OnClicked_Lambda([Current,Window,Viewport,Close]()
				{
					if (auto W = Window(); W && W->GetNativeWindow())
					{
						switch (Current())
						{
						case EAction::Minimize: W->Minimize(); break;
						case EAction::Maximize: W->Maximize(); break;
						case EAction::Restore:
							if (W->GetWindowMode() == EWindowMode::Windowed) W->Restore();
							else Viewport->HandleToggleFullscreenCommand();
							break;
						case EAction::Close: Close.ExecuteIfBound(); break;
						}
					}
					return FReply::Handled();
				})
				[SNew(SGlyph).Action_Lambda(Current)]
			];
		}
		return Row;
	}
}
