// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "TSAVLEDWall.h"
#include "Drape/TSAVDrape.h"

#include "TSAVBackdrop.generated.h"

/** Detached draft retained for edits across project saves. */
USTRUCT()
struct TSAVPREVISRUNTIME_API FTSAVBackdropSpec : public FTSAVLEDShape
{
	GENERATED_BODY()
	FTSAVBackdropSpec() { bAudienceOrder=true; }
	UPROPERTY() bool bEnabled = false;
	UPROPERTY() float BottomCm = 0;    // Clear height above the finished deck.
	UPROPERTY() float SetbackCm = 0;   // Inset on the deck, extra upstage clearance when flown or on towers.
	UPROPERTY() FName Output = TEXT("Aux 1");
	UPROPERTY() bool bFlown = false;
	UPROPERTY() bool bUseFantekTowers = false;
	UPROPERTY() FTSAVF34Settings HeaderRig = FTSAVDrapeSpec().HeaderRig;
	bool OnDeck() const { return !bFlown && !bUseFantekTowers; }
	UPROPERTY() int32 PanelResolutionX = 128;
	UPROPERTY() int32 PanelResolutionY = 128;
	UPROPERTY() bool bShowPanelSeams = false;
	UPROPERTY() float EmissiveStrength = 3;
	UPROPERTY() float PanelWatts = 200;
	UPROPERTY() float PanelPowerFactor = .95f;
	UPROPERTY() float CircuitVolts = 120;
	UPROPERTY() int32 PanelsPerCircuit = 8;
	UPROPERTY() bool bPanelPowerConfirmed = false;
	UPROPERTY() ETSAVLEDLinkPattern LinkPattern = ETSAVLEDLinkPattern::RowsSerpentine;
	UPROPERTY() ETSAVLEDSubpixelLayout SubpixelLayout = ETSAVLEDSubpixelLayout::None;
	UPROPERTY() float SubpixelStrength = 1;
	UPROPERTY() bool bUseCanvasMapping = false;
	UPROPERTY() FIntPoint CanvasResolution = FIntPoint(1536,768);
	UPROPERTY() FIntPoint CanvasPosition = FIntPoint::ZeroValue;
	TWeakObjectPtr<UTSAVLEDPanelDefinition> Definition;

	FIntPoint Resolution() const { return FIntPoint(Columns*PanelResolutionX,Rows*PanelResolutionY); }
	void ApplyTo(ATSAVLEDWall& Wall) const;
	void ReadFrom(const ATSAVLEDWall& Wall);
	void Resize(int32 InColumns, int32 InRows);
	void Bend(float Angle, bool bSmooth);
	bool Validate(FString& Reason) const;
};
