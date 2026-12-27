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
		Add(FText::FromString(TEXT("Focus positions")),A::FocusMarks);
		Add(FText::FromString(TEXT("Art-Net output")),A::ArtNetOutput);
		Add(FText::FromString(TEXT("Export full lighting patch (CSV)")),A::ExportLightPatch);
		Add(NSLOCTEXT("TSAVPreVis","MenuLaserPreview","Laser preview and ILDA"),A::OpenLaserPreview);
		Add(NSLOCTEXT("TSAVPreVis","MenuRigTools","Fixture arrays and MVR / GDTF"),A::OpenRigTools);
		Add(NSLOCTEXT("TSAVPreVis","MenuDMXConnections","DMX connections and monitor"),A::OpenDMXConnections);
		Add(NSLOCTEXT("TSAVPreVis","MenuLightingShow","Light show   /   scenes and playback"),A::OpenLightingShow);
		Add(NSLOCTEXT("TSAVPreVis","MenuTimeline","Show timeline   /   MIDI and timecode"),A::OpenTimeline);
		Add(NSLOCTEXT("TSAVPreVis","MenuDMXFixture","Add DMX fixture"),A::AddDMXFixture);
		Add(NSLOCTEXT("TSAVPreVis","MenuPointLight","Add point light"),A::AddPointLight);
		Add(NSLOCTEXT("TSAVPreVis","MenuSpotLight","Add spot light"),A::AddSpotLight);
		Add(NSLOCTEXT("TSAVPreVis","MenuRectLight","Add rect light"),A::AddRectLight);
	}
	TSharedRef<SWidget> Button(TWeakObjectPtr<UTSAVMainWidget> Owner);
	TSharedRef<SWidget> BlindButton(TWeakObjectPtr<UWorld> World,FSimpleDelegate OnChanged);
	TSharedRef<SWidget> BlindStatus(TWeakObjectPtr<UWorld> World);
}
