// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "TSAVLEDWall.h"
#include "Drape/TSAVDrape.h"

/** Detached wizard draft. Only the resulting regular LED wall goes into a show. */
struct TSAVPREVISRUNTIME_API FTSAVBackdropSpec : public FTSAVLEDShape
{
	FTSAVBackdropSpec() { bAudienceOrder=true; }
	bool bEnabled = false;
	float BottomCm = 0;    // Clear height above the finished deck.
	float SetbackCm = 0;   // Inset on the deck, extra upstage clearance when flown or on towers.
	FName Output = TEXT("Aux 1");
	bool bFlown = false;
	bool bUseFantekTowers = false;
	FTSAVF34Settings HeaderRig = FTSAVDrapeSpec().HeaderRig;
	bool OnDeck() const { return !bFlown && !bUseFantekTowers; }
	int32 PanelResolutionX = 128;
	int32 PanelResolutionY = 128;
	bool bShowPanelSeams = false;
	float EmissiveStrength = 3;
	float PanelWatts = 200;
	float PanelPowerFactor = .95f;
	float CircuitVolts = 120;
	int32 PanelsPerCircuit = 8;
	bool bPanelPowerConfirmed = false;
	ETSAVLEDLinkPattern LinkPattern = ETSAVLEDLinkPattern::RowsSerpentine;
	ETSAVLEDSubpixelLayout SubpixelLayout = ETSAVLEDSubpixelLayout::None;
	float SubpixelStrength = 1;
	bool bUseCanvasMapping = false;
	FIntPoint CanvasResolution = FIntPoint(1536,768);
	FIntPoint CanvasPosition = FIntPoint::ZeroValue;
	TWeakObjectPtr<UTSAVLEDPanelDefinition> Definition;

	FIntPoint Resolution() const { return FIntPoint(Columns*PanelResolutionX,Rows*PanelResolutionY); }
	void ApplyTo(ATSAVLEDWall& Wall) const;
	void ReadFrom(const ATSAVLEDWall& Wall);
	void Resize(int32 InColumns, int32 InRows);
	void Bend(float Angle, bool bSmooth);
	bool Validate(FString& Reason) const;
};
