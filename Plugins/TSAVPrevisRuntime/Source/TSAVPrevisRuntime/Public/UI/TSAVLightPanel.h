// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Lighting/TSAVBeat.h"
#include "Lighting/TSAVFader.h"
#include "TSAVLightPanel.generated.h"

class ATSAVDMXFixture;
class ATSAVBasicLight;
struct FTSAVLightMotion;
namespace TSAVCalc { struct FExpression; }

/** Non-modal light inspector. The central viewport remains available for aiming. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVLightPanel final : public UUserWidget
{
	GENERATED_BODY()
public:
	bool bDocked=false;
	/** Console gestures use their own ordered selection, independent of inspector tabs. */
	void SelectConsoleLights(const TArray<TWeakObjectPtr<AActor>>& Lights);
	TFunction<void(bool)> OnAimChanged;
	TArray<AActor*> AimTargets() const;
	static bool CanControl(AActor* Actor);
	void Select(AActor* Actor);
	void Dismiss();
	void Sync(AActor* Current, bool bObscured);
	bool IsOpen() const { return bOpen; }
	bool IsDraggingFader() const { return !DragChannel.IsNone(); }
	bool IsTargeting() const { return bOpen && bAiming && IsVisible(); }
	void CancelAim();
	void AimAtCursor(const FVector& Eye, const FVector& Direction, bool bShift=false);
	bool IsDrawingLine() const { return IsTargeting() && bDrawingLine; }
	bool UpdateAimLine(const FVector& Eye,const FVector& Direction,bool bRelease);
	void DrawAimPreview() const;
	AActor* ActiveAimLight() const;
	FText AimHint() const;
	void Report(const FString& Result, const FString& Path);
	void ShowEffects(bool bShow);
	void ApplyQuickLook(ATSAVDMXFixture* Primary, const TMap<FName,float>& Changes, const FLinearColor* Swatch, const TMap<FName,FString>* Relative=nullptr);
#if !UE_BUILD_SHIPPING
	bool CheckControls();
	void PreviewChase();
	bool CheckGroupControls(ATSAVDMXFixture* Peer, ATSAVDMXFixture* Locked, ATSAVBasicLight* Spot);
	void BeginReviewAim(bool bStep=false,bool bCross=false) { bCrossShoot=bCross;ToggleAim(false,bStep); }
#endif
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	TWeakObjectPtr<AActor> Selected;
	TWeakObjectPtr<ATSAVDMXFixture> Fixture;
	TWeakObjectPtr<ATSAVBasicLight> Basic;
	FString Message, ExportPath, EditLabel;
	// Membership is fixed for a full slider gesture. Store independent before states so undo restores differences.
	TArray<TWeakObjectPtr<AActor>> Members;
	TArray<TWeakObjectPtr<AActor>> ConsoleLights;
	bool bConsole=false;
	TArray<FString> Before;
	FName DragChannel;
	FTSAVFader Drag;
	void BeginFader(const FString& Label,FName Channel);
	void MoveFader(FName Channel,float Position);
	float FaderPosition(FName Channel) const;
	TWeakObjectPtr<ATSAVBasicLight> SpotReference;
	TWeakObjectPtr<ATSAVDMXFixture> PanReference, TiltReference;
	int32 DMXCount=0;
	bool bCircle=false;
	void RefreshGroup();
	bool CanUseLane(int32 Index) const;
	ATSAVDMXFixture* LaneReference(int32 Index) const;
	bool Mixed(FName Channel) const;
	bool EffectsRunning() const;
	void Spread(bool bFan,int32 Direction=0);
	void SetTempo(float BPM,int32 Beat=0, const TSAVCalc::FExpression* Formula=nullptr);
	void TapTempo(double Time);
	bool InScope(int32 Index) const;
	FTSAVTapTempo Tap;
	int32 ChaseOrder=0;
	bool bAllActive=false;
	int32 LinkedLane=INDEX_NONE;
	bool bOpen=false, bAiming=false, bRotate=false, bEffects=false, bMore=false;
	int32 Lane=0;
	int32 TargetCount=0;
	bool bCrossShoot=false, bDrawingLine=false, bLineArmed=false;
	bool bCtrlOnPress=false, bShiftOnPress=false;
	FVector LineStart=FVector::ZeroVector, LineEnd=FVector::ZeroVector;
	TArray<TWeakObjectPtr<AActor>> AimQueue;
	int32 AimIndex=0, AimedCount=0;
	void AdvanceAim(bool bPlaced);
	void ResetAim();
	TSharedRef<SWidget> AimControls();
	bool Editable() const;
	bool MovableHead() const;
	void Begin(const FString& Label);
	void Finish();
	void Edit(const FString& Label, TFunctionRef<void()> Work);
	void ToggleAim(bool bMoveMount,bool bStep=false,bool bLine=false);
	void Change(FName Channel, float Value, const FTSAVFader* Gesture=nullptr, const TSAVCalc::FExpression* Formula=nullptr);
	void Color(FLinearColor Value);
	void SetAccent(FLinearColor Value);
	TSharedRef<SWidget> ColorSwatches(bool bAccent);
	TSharedRef<SWidget> FixtureCustomizations();
	float Read(FName Channel) const;
	FTSAVLightMotion Motion(int32 Index) const;
	void SetWave(int32 Wave);
	void Preset(int32 Index);
	TSharedRef<SWidget> Button(const FString& Label, TFunction<void()> Run, TFunction<bool()> Active = {}, TFunction<FText()> DynamicCaption = {}, TFunction<void()> Pressed = {});
	TSharedRef<SWidget> Slider(const FString& Label, FName Channel);
	TSharedRef<SWidget> LookPage();
	TSharedRef<SWidget> EffectsPage();
};
