// Copyright TSAV. All Rights Reserved.
#pragma once

#if !UE_BUILD_SHIPPING
#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace TSAVDragReview
{
	// Run only in unattended review windows. Let the widget layout and hit-test
	// grid settle, then exercise the actual Slate event route including capture.
	template<typename T>
	void AfterLayout(T Review)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Review,Frames=0](float) mutable
			{
				if (++Frames<5) return true;
				Review();
				return false;
			}));
	}
	inline bool Drag(const TSharedRef<SWidget>& Target,const FVector2D& A,const FVector2D& B)
	{
		auto& Slate=FSlateApplication::Get();
		const auto Window=Slate.FindWidgetWindow(Target);
		if (!Window) return false;
		const TArray<TSharedRef<SWindow>> Windows{Window.ToSharedRef()};
		const TSet<FKey> Down{EKeys::LeftMouseButton}, Up;
		auto Pointer=[&](FVector2D From,FVector2D To,const TSet<FKey>& Buttons,FKey Key)
		{
			return FPointerEvent(FSlateApplication::CursorPointerIndex,To,From,Buttons,Key,0.f,FModifierKeysState());
		};
		const auto Start=Slate.LocateWindowUnderMouse(A,Windows);
		if (!Start.IsValid()) return false;
		const bool bDown=Slate.RoutePointerDownEvent(Start,Pointer(A,A,Down,EKeys::LeftMouseButton)).IsEventHandled();
		const auto End=Slate.LocateWindowUnderMouse(B,Windows);
		const bool bMoved=Slate.RoutePointerMoveEvent(End,Pointer(A,B,Down,EKeys::Invalid),false);
		const bool bUp=Slate.RoutePointerUpEvent(End,Pointer(B,B,Up,EKeys::LeftMouseButton)).IsEventHandled();
		return bDown && bMoved && bUp;
	}
}
#endif
