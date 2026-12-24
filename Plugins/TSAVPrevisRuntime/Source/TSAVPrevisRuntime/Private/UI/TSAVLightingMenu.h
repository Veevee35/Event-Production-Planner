// Copyright TSAV. All Rights Reserved.
#pragma once

#include "UI/TSAVMenuButton.h"

class UTSAVMainWidget;
namespace TSAVLightingMenu
{
	// Keep the viewport, lighting desk and patch editor in lockstep.
	inline void Entries(TFunctionRef<void(const FText&, ETSAVMenuAction)> Add)
	{
		using A=ETSAVMenuAction;
		Add(FText::FromString(TEXT("Light console   /   fixtures and groups")),A::OpenLightConsole);
		Add(FText::FromString(TEXT("Patch   /   DMX addresses")),A::OpenLightPatch);
		Add(FText::FromString(TEXT("Art-Net output")),A::ArtNetOutput);
		Add(FText::FromString(TEXT("Export full lighting patch (CSV)")),A::ExportLightPatch);
		Add(NSLOCTEXT("TSAVPreVis","MenuLaserPreview","Laser Preview and ILDA"),A::OpenLaserPreview);
		Add(NSLOCTEXT("TSAVPreVis","MenuRigTools","Fixture Arrays and MVR / GDTF"),A::OpenRigTools);
		Add(NSLOCTEXT("TSAVPreVis","MenuDMXConnections","DMX Connections and Monitor"),A::OpenDMXConnections);
		Add(NSLOCTEXT("TSAVPreVis","MenuLightingShow","Light show   /   scenes and playback"),A::OpenLightingShow);
		Add(NSLOCTEXT("TSAVPreVis","MenuTimeline","Show timeline   /   MIDI and timecode"),A::OpenTimeline);
		Add(NSLOCTEXT("TSAVPreVis","MenuDMXFixture","Add DMX Fixture"),A::AddDMXFixture);
		Add(NSLOCTEXT("TSAVPreVis","MenuPointLight","Add Point Light"),A::AddPointLight);
		Add(NSLOCTEXT("TSAVPreVis","MenuSpotLight","Add Spot Light"),A::AddSpotLight);
		Add(NSLOCTEXT("TSAVPreVis","MenuRectLight","Add Rect Light"),A::AddRectLight);
	}
	TSharedRef<SWidget> Button(TWeakObjectPtr<UTSAVMainWidget> Owner);
	TSharedRef<SWidget> BlindButton(TWeakObjectPtr<UWorld> World,FSimpleDelegate OnChanged);
	TSharedRef<SWidget> BlindStatus(TWeakObjectPtr<UWorld> World);
}
