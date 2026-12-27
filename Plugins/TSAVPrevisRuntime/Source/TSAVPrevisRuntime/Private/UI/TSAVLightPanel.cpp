// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVLightPanel.h"
#include "UI/TSAVCalculation.h"
#include "Framework/Application/SlateApplication.h"

#include "TSAVDialogStyle.h"
#include "TSAVDMXFixture.h"
#include "Lighting/TSAVBasicLights.h"
#include "Lighting/TSAVLightTools.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Engine/GameInstance.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Misc/Paths.h"
#include "HAL/PlatformProcess.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "HAL/PlatformTime.h"
#include "UI/STSAVLightFader.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVLightPanelUI
{
	const FLinearColor Paper(.88f,.93f,.99f), Muted(.49f,.61f,.74f);
	const FLinearColor Mint(.16f,.87f,.74f), ButtonBackground(.080f,.124f,.177f);
	const FLinearColor Ink(.008f,.025f,.040f);
	const TCHAR* Lanes[] = {TEXT("Pan"),TEXT("Tilt"),TEXT("Zoom"),TEXT("Intensity"),TEXT("Color"),TEXT("Gobo")};
	constexpr int32 ColorLane=static_cast<int32>(ETSAVLightLane::Color);
	const TCHAR* Waves[] = {TEXT("Off"),TEXT("Sine"),TEXT("Triangle"),TEXT("Pulse"),TEXT("Ramp up"),TEXT("Ramp down"),
		TEXT("Color flick"),TEXT("Double flick"),TEXT("Decay"),TEXT("Crossfade"),TEXT("Steps"),TEXT("Shuffle")};
	static_assert(UE_ARRAY_COUNT(Waves)==TSAVColorWave::Count);
	static FSlateFontInfo Font(int32 Size=11, bool bBold=false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular",Size);
	}
	static TSharedRef<STextBlock> Label(const FString& Caption, FLinearColor Tint=Muted, int32 Size=10, bool bBold=false)
	{
		return SNew(STextBlock).Font(Font(Size,bBold)).Text(FText::FromString(Caption)).ColorAndOpacity(Tint).AutoWrapText(true);
	}
	static EVisibility If(bool bShow) { return bShow ? EVisibility::Visible : EVisibility::Collapsed; }
}

namespace TSAVLightPanelUI
{
	static bool EditableLight(AActor* Actor)
	{
		const auto* Info=IsValid(Actor)?Actor->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
		if(auto* Head=Cast<ATSAVDMXFixture>(Actor); Head && Head->IsShowAccessory())return false;
		return Info && !Info->bLocked && Info->bVisible && !Actor->IsHidden() &&
			(Actor->IsA<ATSAVDMXFixture>() || Actor->IsA<ATSAVBasicLight>());
	}
	static bool HasAxis(const ATSAVDMXFixture* Head,int32 Index)
	{
		if(!Head)return false;
		if(Head->IsPerimeterMount())return true;
		if(Index==0)return !FMath::IsNearlyEqual(Head->PanMinDegrees,Head->PanMaxDegrees);
		if(Index==1)return !FMath::IsNearlyEqual(Head->TiltMinDegrees,Head->TiltMaxDegrees);
		return true;
	}
	static bool MotionField(FName Key)
	{
		return Key==TEXT("Depth") || Key==TEXT("Rate") || Key==TEXT("Phase") || Key==TEXT("Width");
	}
	static bool Supports(AActor* Actor,FName Key,int32 Lane)
	{
		if(const auto* Head=Cast<ATSAVDMXFixture>(Actor))
		{
			if(MotionField(Key))return HasAxis(Head,Lane);
			if(Key==TEXT("Pan"))return HasAxis(Head,0);
			if(Key==TEXT("Tilt"))return HasAxis(Head,1);
			return true;
		}
		if(!Actor || !Actor->IsA<ATSAVBasicLight>())return false;
		if(Key==TEXT("Zoom") || Key==TEXT("Focus"))return Actor->IsA<ATSAVBasicSpot>();
		return Key==TEXT("Dimmer") || Key==TEXT("Red") || Key==TEXT("Green") || Key==TEXT("Blue");
	}
	static FTSAVLightMotion ReadMotion(const ATSAVDMXFixture* Head,int32 Index)
	{
		if(Head && Head->PreviewEffects.IsValidIndex(Index))return Head->PreviewEffects[Index];
		FTSAVLightMotion Initial;
		Initial.Depth=Index<2 ? .15f : 1.f;
		return Initial;
	}
	static FTSAVLightMotion& EditMotion(ATSAVDMXFixture* Head,int32 Index)
	{
		while(Head->PreviewEffects.Num()<=Index)
		{
			const auto Initial=ReadMotion(nullptr,Head->PreviewEffects.Num());
			Head->PreviewEffects.Add(Initial);
		}
		return Head->PreviewEffects[Index];
	}
	static float ValueOf(AActor* Actor,FName Key,int32 Lane)
	{
		if(auto* Head=Cast<ATSAVDMXFixture>(Actor))
		{
			if(!MotionField(Key))return Head->GetPreviewChannel(Key);
			const auto Fx=ReadMotion(Head,Lane);
			if(Key==TEXT("Depth"))return Fx.Depth;
			if(Key==TEXT("Width"))return Fx.Width;
			if(Key==TEXT("Rate"))return FMath::Loge(FMath::Max(1.f,FTSAVTapTempo::BPM(Fx.Seconds)))/FMath::Loge(FTSAVTapTempo::MaxBPM);
			return Fx.Phase;
		}
		if(auto* Lamp=Cast<ATSAVBasicLight>(Actor))return Lamp->Read(Key);
		return 0.f;
	}
}

bool UTSAVLightPanel::CanControl(AActor* Actor)
{
	return TSAVLightPanelUI::EditableLight(Actor);
}

void UTSAVLightPanel::SelectConsoleLights(const TArray<TWeakObjectPtr<AActor>>& Lights)
{
	Finish();
	bConsole=true;
	ConsoleLights=Lights;
	const bool bKeepEffects=bEffects;
	const int32 PreviousLane=Lane;
	Select(Lights.IsEmpty()?nullptr:Lights[0].Get());
	if(CanUseLane(PreviousLane))Lane=PreviousLane;
	ShowEffects(bKeepEffects);
}

void UTSAVLightPanel::RefreshGroup()
{
	using namespace TSAVLightPanelUI;
	Members.Reset();
	Basic=Cast<ATSAVBasicLight>(Selected.Get());
	Fixture.Reset();
	PanReference.Reset();
	TiltReference.Reset();
	SpotReference.Reset();
	DMXCount=TargetCount=0;
	bCircle=false;
	auto Add=[&](AActor* Actor)
	{
		if(!EditableLight(Actor))return;
		Members.Add(Actor);
		if(auto* Head=Cast<ATSAVDMXFixture>(Actor);(!Head || Head->ProjectsBeam()) && !Actor->IsA<ATSAVBasicPoint>())++TargetCount;
		if(auto* Head=Cast<ATSAVDMXFixture>(Actor))
		{
			++DMXCount;
			if(!Fixture.IsValid())Fixture=Head;
			if(HasAxis(Head,0) && !PanReference.IsValid())PanReference=Head;
			if(HasAxis(Head,1) && !TiltReference.IsValid())TiltReference=Head;
			bCircle |= HasAxis(Head,0) && HasAxis(Head,1);
		}
		else if(Actor->IsA<ATSAVBasicSpot>() && !SpotReference.IsValid())SpotReference=CastChecked<ATSAVBasicSpot>(Actor);
	};
	Add(Selected.Get());
	if(bConsole)
	{
		for(const auto& Light:ConsoleLights)if(Light.Get()!=Selected.Get())Add(Light.Get());
		return;
	}
	auto* Sel=GetOwningLocalPlayer()?GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
	if(Sel && Sel->IsSelected(Selected.Get()))
		for(auto* Actor:Sel->GetSelectedActors())if(Actor!=Selected.Get())Add(Actor);
}

void UTSAVLightPanel::Select(AActor* Actor)
{
	Finish();
	Selected=Actor;
	Tap.Reset(); LinkedLane=INDEX_NONE; bAllActive=false;
	if (!IsValid(Actor) || (!Actor->IsA<ATSAVDMXFixture>() && !Actor->IsA<ATSAVBasicLight>())) { Dismiss(); return; }
	RefreshGroup();
	Message.Reset();
	ExportPath.Reset();
	Lane=CanUseLane(0)?0:CanUseLane(1)?1:3;
	bOpen=true;
	ResetAim();
	bEffects=bRotate=false;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void UTSAVLightPanel::Dismiss()
{
	Finish();
	ResetAim();
	bOpen=false;
	TargetCount=DMXCount=0;
	Members.Reset();
	SpotReference.Reset();
	PanReference.Reset();
	TiltReference.Reset();
	Selected.Reset();
	Fixture.Reset();
	Basic.Reset();
	ExportPath.Empty();
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTSAVLightPanel::Sync(AActor* Current, bool bObscured)
{
	if (!bOpen) return;
	// The inspector keeps its active tab when the user locks a light or temporarily
	// switches to a camera. Restore its controls on unlock or return to editing.
	if (bDocked && Selected.IsValid() && !Current)
	{
		bObscured=true;
	}
	else if ((Selected.IsValid() || Fixture.IsStale() || Basic.IsStale()) && (!Editable() || Selected.Get()!=Current))
	{
		Dismiss();
		return;
	}
	if (bObscured && bAiming) CancelAim();
	if (bAiming && !AimQueue.IsEmpty() && !ActiveAimLight()) AdvanceAim(false);
	if (bObscured) Finish();
	if (!bObscured && Current && Members.IsEmpty()) RefreshGroup();
	const ESlateVisibility Wanted=bObscured ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible;
	if (GetVisibility()!=Wanted) SetVisibility(Wanted);
}

void UTSAVLightPanel::Report(const FString& Result, const FString& Path)
{
	Message=Result;
	ExportPath=Path;
	bOpen=true;
	ResetAim();
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

bool UTSAVLightPanel::Editable() const
{
	return TSAVLightPanelUI::EditableLight(Selected.Get());
}

bool UTSAVLightPanel::MovableHead() const
{
	return PanReference.IsValid() || TiltReference.IsValid();
}

void UTSAVLightPanel::Begin(const FString& Label)
{
	if (!Before.IsEmpty() || !Editable())return;
	RefreshGroup();
	for(const auto& Member:Members)
	{
		auto* State=Cast<ITSAVStateSerializable>(Member.Get());
		Before.Add(State?State->CaptureTSAVState():FString());
	}
	EditLabel=Label;
}

void UTSAVLightPanel::Finish()
{
	DragChannel=NAME_None;
	Drag.Reset();
	if (Before.IsEmpty()) return;
	TArray<FString> States;
	TArray<AActor*> Actors;
	for(int32 I=0;I<Members.Num() && Before.IsValidIndex(I);++I)
	{
		if(!Members[I].IsValid() || Before[I].IsEmpty())continue;
		Actors.Add(Members[I].Get());
		States.Add(MoveTemp(Before[I]));
	}
	Before.Reset();
	if(Actors.IsEmpty() || !GetGameInstance())return;
	if(auto* Commands=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>())
		Commands->CommitAppliedActorStates(Actors,States,FText::FromString(EditLabel));
}
void UTSAVLightPanel::Edit(const FString& Label, TFunctionRef<void()> Work)
{
	if (!Editable()) return;
	if (IsDraggingFader()) Finish();
	Begin(Label);
	Work();
	Finish();
}

void UTSAVLightPanel::ShowEffects(bool bShow)
{
	bEffects=bShow && Fixture.IsValid();
}

ATSAVDMXFixture* UTSAVLightPanel::LaneReference(int32 Index) const
{
	if(Index==0)return PanReference.Get();
	if(Index==1)return TiltReference.Get();
	return Fixture.Get();
}
bool UTSAVLightPanel::CanUseLane(int32 Index) const
{
	return LaneReference(Index)!=nullptr;
}
FTSAVLightMotion UTSAVLightPanel::Motion(int32 Index) const
{
	return TSAVLightPanelUI::ReadMotion(LaneReference(Index),Index);
}
bool UTSAVLightPanel::EffectsRunning() const
{
	for(const auto& Member:Members)
		if(auto* Head=Cast<ATSAVDMXFixture>(Member.Get()))
			if(Head->PreviewEffects.ContainsByPredicate([](const FTSAVLightMotion& Fx){return Fx.Wave>0 && Fx.Depth>0;}))return true;
	return false;
}
void UTSAVLightPanel::SetWave(int32 Wave)
{
	using namespace TSAVLightPanelUI;
	if(!CanUseLane(Lane))return;
	Edit(TEXT("Light effect"),[&]
	{
		for(const auto& Member:Members)
		{
			auto* Head=Cast<ATSAVDMXFixture>(Member.Get());
			if(!HasAxis(Head,Lane))continue;
			if(!Wave && !Head->PreviewEffects.IsValidIndex(Lane))continue;
			auto& Fx=EditMotion(Head,Lane);
			Fx.Wave=Wave;
			if(!Wave){Fx.ChaseCount=1;Fx.ChaseIndex=0;}
			Head->RestartMotion(Lane);
			Head->RefreshPreview();
		}
	});
	Message.Reset();
}
void UTSAVLightPanel::Preset(int32 Index)
{
	using namespace TSAVLightPanelUI;
	if(!Fixture.IsValid())return;
	Edit(TEXT("Light effect preset"),[&]
	{
		for(const auto& Member:Members)
		{
			auto* Head=Cast<ATSAVDMXFixture>(Member.Get());
			if(!Head)continue;
			if(Index==1 && (!HasAxis(Head,0) || !HasAxis(Head,1)))continue;
			auto Set=[&](int32 I,int32 Wave,float Seconds,float Depth,float Phase=0.f)
			{
				auto& Fx=EditMotion(Head,I);
				Fx.Wave=Wave; Fx.Seconds=Seconds; Fx.Depth=Depth; Fx.Phase=Phase;
				Fx.ChaseCount=1; Fx.ChaseIndex=0;
				Head->RestartMotion(I);
			};
			if (Index==0) { Head->PreviewEffects.Reset(); Lane=CanUseLane(0)?0:CanUseLane(1)?1:3; }
			if (Index==1) { Set(0,1,5.f,.09f); Set(1,1,5.f,.18f,.25f); Lane=0; }
			if (Index==2) { Set(2,1,3.f,.65f); Set(3,1,3.f,.8f); Lane=3; }
			if (Index==3) { Set(4,4,7.f,1.f); Lane=4; }
			if (Index==4) { Set(5,4,8.f,1.f); Lane=5; }
			if (Index==5 || Index==6)
			{
				Lane=ColorLane;
				Set(Lane,Index==5?TSAVColorWave::Flick:TSAVColorWave::Crossfade,Index==5?.75f:3.f,1.f);
				if(Index==5)EditMotion(Head,Lane).Width=.2f;
			}
			Head->RefreshPreview();
		}
	});
	LinkedLane=Index==1?1:Index==2?2:INDEX_NONE;
	Tap.Reset();
	Message=Index?TEXT("Effect added. Stop all effects to see the base look."):TEXT("All local effects stopped.");
}

bool UTSAVLightPanel::InScope(int32 Index) const
{
	return bAllActive || Index==Lane || Index==LinkedLane;
}

void UTSAVLightPanel::SetTempo(float BPM,int32 Beat,const TSAVCalc::FExpression* Formula)
{
	using namespace TSAVLightPanelUI;
	if (!FMath::IsFinite(BPM) || !CanUseLane(Lane)) return;
	const float Period=FTSAVTapTempo::Period(BPM);
	Edit(TEXT("Set effect tempo"),[&]
	{
		for(const auto& Member:Members)
		{
			auto* Head=Cast<ATSAVDMXFixture>(Member.Get());
			if(!Head)continue;
			if(HasAxis(Head,Lane))EditMotion(Head,Lane);
			for(int32 I=0; I<Head->PreviewEffects.Num(); ++I)
			{
				auto& Fx=Head->PreviewEffects[I];
				if(!InScope(I) || !HasAxis(Head,I) || (I!=Lane && Fx.Wave==0)) continue;
				Fx.Seconds=Formula ? FTSAVTapTempo::Period(float(FMath::Clamp(Formula->Apply(FTSAVTapTempo::BPM(Fx.Seconds)),1.,double(FTSAVTapTempo::MaxBPM)))) : Period;
				Head->RestartMotion(I,Beat);
			}
			Head->RefreshPreview();
		}
	});
	Message.Reset();
}

void UTSAVLightPanel::TapTempo(double Time)
{
	const float BPM=Tap.Tap(Time);
	if(BPM>0) SetTempo(BPM,Tap.CurrentBeat());
}

void UTSAVLightPanel::Spread(bool bFan,int32 Direction)
{
	using namespace TSAVLightPanelUI;
	if(!Direction && !Motion(Lane).Wave && !bAllActive){Message=TEXT("Choose a wave first.");return;}
	Edit(Direction?TEXT("Chase selected lights"):bFan?TEXT("Fan light effect"):TEXT("Sync light effect"),[&]
	{
		const auto* Selection=GetOwningLocalPlayer()?GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>():nullptr;
		const auto Order=Selection?Selection->GetSelectedActors():TArray<AActor*>();
		int32 Changed=0;
		for(int32 I=0;I<static_cast<int32>(ETSAVLightLane::Count);++I)
		{
			if(!InScope(I))continue;
			TArray<ATSAVDMXFixture*> Heads;
			for(const auto& Member:Members)
			{
				auto* Head=Cast<ATSAVDMXFixture>(Member.Get());
				if(!HasAxis(Head,I))continue;
				if(I==LinkedLane && !HasAxis(Head,Lane))continue;
				if(I!=Lane && !ReadMotion(Head,I).Wave)continue;
				Heads.Add(Head);
			}
			if(Heads.Num()<2)continue;
			auto Reference=ReadMotion(Heads[0],I);
			if(!Reference.Wave)
			{
				if(!Direction)continue;
				Reference.Wave=I==3?3:I>=4?4:1;
				if(!Heads[0]->PreviewEffects.IsValidIndex(I))Reference.Seconds=.5f;
			}
			// Selection order follows Ctrl-clicks. Patch order walks each DMX
			// universe. Row order uses the stage width, then the depth.
			Heads.StableSort([&](const ATSAVDMXFixture& A,const ATSAVDMXFixture& B)
			{
				if(Direction && ChaseOrder==1)
					return !bConsole && Order.IndexOfByKey(&A)<Order.IndexOfByKey(&B); // Console Members already follow tap order.
				if(Direction && ChaseOrder==2)
				{
					const auto* PA=A.GetFixturePatch();
					const auto* PB=B.GetFixturePatch();
					if(!PA || !PB)return PA!=nullptr;
					if(PA->GetUniverseID()!=PB->GetUniverseID())return PA->GetUniverseID()<PB->GetUniverseID();
					return PA->GetStartingChannel()<PB->GetStartingChannel();
				}
				const FVector Left=A.GetActorLocation(), Right=B.GetActorLocation();
				return Left.Y==Right.Y?Left.X<Right.X:Left.Y<Right.Y;
			});
			const float Offset=I==1 && LinkedLane==1 ? .25f : 0.f;
			for(int32 J=0;J<Heads.Num();++J)
			{
				auto* Head=Heads[J];
				auto& Fx=EditMotion(Head,I);
				if(I==Lane || I==LinkedLane)Fx=Reference;
				Fx.Phase=bFan?FMath::Frac(Offset+float(J)/Heads.Num()):Offset;
				Fx.ChaseCount=Direction ? Heads.Num() : 1;
				Fx.ChaseIndex=Direction>0 ? J : Direction<0 ? Heads.Num()-1-J : 0;
				if (Direction)Fx.Seconds=Reference.Seconds;
				Head->RestartMotion(I);
				Head->RefreshPreview();
			}
			Changed=FMath::Max(Changed,Heads.Num());
		}
		if(!Changed){Message=TEXT("Select two lights that support this effect.");return;}
		Message=Direction?FString::Printf(TEXT("Chasing %d fixtures, one per beat."),Changed):
			bFan?FString(TEXT("Wave spread across the selected row.")):FString(TEXT("Selected wave synchronized."));
	});
}

float UTSAVLightPanel::Read(FName Channel) const
{
	using namespace TSAVLightPanelUI;
	if(Supports(Selected.Get(),Channel,Lane))return ValueOf(Selected.Get(),Channel,Lane);
	if(MotionField(Channel))return ValueOf(LaneReference(Lane),Channel,Lane);
	if(Channel==TEXT("Pan"))return ValueOf(PanReference.Get(),Channel,Lane);
	if(Channel==TEXT("Tilt"))return ValueOf(TiltReference.Get(),Channel,Lane);
	return Fixture.IsValid()?ValueOf(Fixture.Get(),Channel,Lane):ValueOf(SpotReference.Get(),Channel,Lane);
}

bool UTSAVLightPanel::Mixed(FName Channel) const
{
	using namespace TSAVLightPanelUI;
	if(DragChannel==Channel)return Drag.bMixed;
	if(Members.Num()<2)return false;
	const float V=Read(Channel);
	for(const auto& Member:Members)
		if(Supports(Member.Get(),Channel,Lane) && !FMath::IsNearlyEqual(ValueOf(Member.Get(),Channel,Lane),V,FTSAVFader::Tolerance))return true;
	return false;
}

float UTSAVLightPanel::FaderPosition(FName Channel) const
{
	if(DragChannel==Channel)return Drag.Position;
	return Mixed(Channel)?FTSAVFader::Center:Read(Channel);
}

void UTSAVLightPanel::BeginFader(const FString& Label,FName Channel)
{
	using namespace TSAVLightPanelUI;
	if(IsDraggingFader())Finish();
	Begin(Label);
	if(Before.IsEmpty())return;
	const bool bRate=Channel==TEXT("Rate");
	constexpr int32 LaneCount=static_cast<int32>(ETSAVLightLane::Count);
	const bool bMixed=Mixed(Channel);
	Drag.Reset(Members.Num()*(bRate?LaneCount:1));
	for(int32 I=0; I<Members.Num(); ++I)
	{
		auto* Actor=Members[I].Get();
		if(!Supports(Actor,Channel,Lane))continue;
		if(!bRate){Drag.Include(I,ValueOf(Actor,Channel,Lane));continue;}
		// A linked effect can have its own speed. Store its original
		// logarithmic position, not the reference lane's period.
		auto* Head=CastChecked<ATSAVDMXFixture>(Actor);
		for(int32 J=0; J<LaneCount; ++J)
			if(J==Lane || (InScope(J) && ReadMotion(Head,J).Wave))
				Drag.Include(I*LaneCount+J,ValueOf(Head,Channel,J));
	}
	// The displayed lane decides whether this is a relative gesture.
	Drag.bMixed=bMixed;
	Drag.Position=bMixed?FTSAVFader::Center:Read(Channel);
	DragChannel=Channel;
}

void UTSAVLightPanel::MoveFader(FName Channel,float Position)
{
	if(DragChannel!=Channel || !FMath::IsFinite(Position))return;
	Drag.Position=FMath::Clamp(Position,0.f,1.f);
	Change(Channel,Drag.Position,&Drag);
}

void UTSAVLightPanel::Change(FName Channel, float Input, const FTSAVFader* Gesture, const TSAVCalc::FExpression* Formula)
{
	using namespace TSAVLightPanelUI;
	if(!FMath::IsFinite(Input))return;
	Input=FMath::Clamp(Input,0.f,1.f);
	const bool bRate=Channel==TEXT("Rate");
	constexpr int32 LaneCount=static_cast<int32>(ETSAVLightLane::Count);
	for(int32 MemberIndex=0;MemberIndex<Members.Num();++MemberIndex)
	{
		auto* Actor=Members[MemberIndex].Get();
		if(!EditableLight(Actor) || !Supports(Actor,Channel,Lane))continue;
		const int32 Index=bRate?MemberIndex*LaneCount+Lane:MemberIndex;
		if(Gesture && !Gesture->Includes(Index))continue;
		const float Value=Formula ? float(FMath::Clamp(Formula->Apply(100.*ValueOf(Actor,Channel,Lane)),0.,100.)*.01) :
			Gesture ? Gesture->At(Index) : Input;
		if(auto* Lamp=Cast<ATSAVBasicLight>(Actor)){Lamp->Set(Channel,Value);continue;}
		auto* Head=CastChecked<ATSAVDMXFixture>(Actor);
		if(MotionField(Channel))
		{
			auto& Fx=EditMotion(Head,Lane);
			if (Channel==TEXT("Depth")) Fx.Depth=Value;
			if (Channel==TEXT("Width")) Fx.Width=Value;
			if (bRate)
			{
				for(int32 I=0; I<Head->PreviewEffects.Num(); ++I)
				{
					auto& Running=Head->PreviewEffects[I];
					if(!InScope(I) || (I!=Lane && Running.Wave==0))continue;
					const int32 RateIndex=MemberIndex*LaneCount+I;
					if(Gesture && (I>=LaneCount || !Gesture->Includes(RateIndex)))continue;
					const float Speed=Gesture?Gesture->At(RateIndex):Value;
					Running.Seconds=FTSAVTapTempo::Period(FMath::Pow(FTSAVTapTempo::MaxBPM,Speed));
				}
			}
			if (Channel==TEXT("Phase")) Fx.Phase=Value;
			Head->RefreshPreview();
			continue;
		}
		// A single RGB fader leaves each head's other color channels and filters alone.
		FDMXNormalizedAttributeValueMap Values;
		Values.Map.Add(FDMXAttributeName(Channel),Value);
		Head->ApplyAttributeValues(Values,true);
	}
}
void UTSAVLightPanel::Color(FLinearColor Value)
{
	for(const auto& Member:Members)
	{
		auto* Actor=Member.Get();
		if(!TSAVLightPanelUI::EditableLight(Actor))continue;
		if(auto* Lamp=Cast<ATSAVBasicLight>(Actor)){Lamp->SetRGB(Value);continue;}
		auto* Head=CastChecked<ATSAVDMXFixture>(Actor);
		FDMXNormalizedAttributeValueMap Values;
		Values.Map.Add(FDMXAttributeName(Head->RedAttribute),Value.R);
		Values.Map.Add(FDMXAttributeName(Head->GreenAttribute),Value.G);
		Values.Map.Add(FDMXAttributeName(Head->BlueAttribute),Value.B);
		for(FName Filter : {TEXT("Cyan"),TEXT("Magenta"),TEXT("Yellow"),TEXT("CTO"),TEXT("ColorWheel"),
				TEXT("ColorAdd_W"),TEXT("ColorAdd_A"),TEXT("ColorAdd_WW"),TEXT("ColorAdd_CW")})
			Values.Map.Add(FDMXAttributeName(Filter),0.f);
		Head->ApplyAttributeValues(Values,true);
	}
}

void UTSAVLightPanel::SetAccent(FLinearColor Value)
{
	using namespace TSAVLightPanelUI;
	Edit(TEXT("Effect accent color"),[&]
	{
		for(const auto& Member:Members)
		{
			auto* Head=Cast<ATSAVDMXFixture>(Member.Get());
			if(!Head)continue;
			EditMotion(Head,ColorLane).Accent=Value.GetClamped();
			Head->RefreshPreview();
		}
	});
}

void UTSAVLightPanel::ApplyQuickLook(ATSAVDMXFixture* Primary, const TMap<FName,float>& Changes, const FLinearColor* Swatch, const TMap<FName,FString>* Relative)
{
	if(!IsValid(Primary))return;
	if(Selected.Get()!=Primary)Select(Primary);
	Edit(TEXT("Adjust light"),[&]
	{
		if (Relative) for (const auto& Pair:*Relative)
		{
			TSAVCalc::FExpression Formula;
			if (!Changes.Contains(Pair.Key) && TSAVCalc::Parse(Pair.Value,Formula)) Change(Pair.Key,0,nullptr,&Formula);
		}
		for(const auto& Pair:Changes)Change(Pair.Key,Pair.Value);
		if(Swatch)Color(*Swatch);
	});
}

TSharedRef<SWidget> UTSAVLightPanel::Button(const FString& Caption, TFunction<void()> Run, TFunction<bool()> Active, TFunction<FText()> DynamicCaption, TFunction<void()> Pressed)
{
	using namespace TSAVLightPanelUI;
	return SNew(SBox).MinDesiredHeight(29)
	[
		SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).IsFocusable(false).HAlign(HAlign_Center).VAlign(VAlign_Center)
		.ContentPadding(FMargin(4,5))
		.ButtonColorAndOpacity_Lambda([Active] { return FSlateColor(Active && Active() ? Mint : ButtonBackground); })
		.OnClicked_Lambda([Run] { Run(); return FReply::Handled(); })
		.OnPressed_Lambda([Pressed] { if(Pressed) Pressed(); })
		[
			SNew(STextBlock).Font(Font(10,true)).Text_Lambda([Caption,DynamicCaption]{ return DynamicCaption?DynamicCaption():FText::FromString(Caption); })
			.ColorAndOpacity_Lambda([Active] { return FSlateColor(Active && Active() ? Ink : Paper); })
		]
	];
}

TSharedRef<SWidget> UTSAVLightPanel::Slider(const FString& Caption, FName Channel)
{
	using namespace TSAVLightPanelUI;
	const bool bPercentEntry=bConsole && !MotionField(Channel) && Channel!=TEXT("GoboRotation") &&
		Channel!=TEXT("PrismRotation") && Channel!=TEXT("GoboSpin");
	return SNew(SBox).MinDesiredHeight(27)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[SNew(SBox).WidthOverride(72)[Label(Caption,Paper)]]
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(2,0,5,0)
		[
			SNew(STSAVLightFader).PreventThrottling(true).IsFocusable(false).SliderBarColor(FLinearColor(.13f,.23f,.31f)).SliderHandleColor(Mint)
			.ToolTipText_Lambda([this,Channel,Caption]{return FText::FromString(Mixed(Channel)?
				TEXT("Drag from center to adjust each light from its own value. Each stops at its limit."):Caption);})
			.Value_Lambda([this,Channel] { return FaderPosition(Channel); })
			.OnMouseCaptureBegin_Lambda([this,Caption,Channel] { BeginFader(Caption,Channel); })
			.OnValueChanged_Lambda([this,Channel](float V){MoveFader(Channel,V);})
			.OnMouseCaptureEnd_Lambda([this,Channel] { if(DragChannel==Channel)Finish(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).Visibility(If(!bPercentEntry)).WidthOverride(47).HAlign(HAlign_Right)
			[
				SNew(STextBlock).ColorAndOpacity(Muted).Font(Font(10))
				.Text_Lambda([this,Channel]
				{
					if(DragChannel==Channel && Drag.bMixed)return FText::FromString(FString::Printf(TEXT("%+.0f%%"),100.f*FTSAVFader::Offset(Drag.Position)));
					if(Mixed(Channel))return FText::FromString(TEXT("Mixed"));
					const float V=Read(Channel);
					if (Channel==TEXT("Rate")) return FText::FromString(FString::Printf(TEXT("%.0f"),FTSAVTapTempo::BPM(Motion(Lane).Seconds)));
					if (Channel==TEXT("Phase") || Channel==TEXT("GoboRotation") || Channel==TEXT("PrismRotation")) return FText::FromString(FString::Printf(TEXT("%.0f deg"),360.f*V));
					if (Channel==TEXT("GoboSpin")) return FText::FromString(FString::Printf(TEXT("%+.0f%%"),200.f*(V-.5f)));
					return FText::FromString(FString::Printf(TEXT("%.0f%%"),100.f*V));
				})
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).Visibility(If(bPercentEntry)).WidthOverride(68)
			[SNew(SOverlay)
			+SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center)
			[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Mint)
				.Visibility_Lambda([this,Channel]{return If(DragChannel==Channel && Drag.bMixed);})
				.Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("%+.1f%%"),100.f*FTSAVFader::Offset(Drag.Position)));})]
			+SOverlay::Slot()
			[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<float>>()).AllowSpin(false).MinValue(0.f).MaxValue(100.f).MaxFractionalDigits(1)
				.Visibility_Lambda([this,Channel]{return DragChannel==Channel && Drag.bMixed?EVisibility::Hidden:EVisibility::Visible;})
				.UndeterminedString(FText::FromString(TEXT("Mixed")))
				.ToolTipText(FText::FromString(Caption+TEXT(" (%)")))
				.Value_Lambda([this,Channel]() -> TOptional<float>
				{
					if(Mixed(Channel))return {};
					return Read(Channel)*100.f;
				})
				.OnUndeterminedValueCommitted_Lambda([this,Channel,Caption](FText Text,ETextCommit::Type How)
				{
					TSAVCalc::FExpression Formula;
					if(How==ETextCommit::OnCleared || (IsDraggingFader() && How!=ETextCommit::OnEnter) || !TSAVCalc::Parse(Text.ToString(),Formula))return;
					Edit(Caption,[&]{Change(Channel,0,nullptr,&Formula);});
				})
				.OnValueCommitted_Lambda([this,Channel,Caption](float Input,ETextCommit::Type How)
				{
					if(How==ETextCommit::OnCleared || !FMath::IsFinite(Input) || (IsDraggingFader() && How!=ETextCommit::OnEnter))return;
					if(Mixed(Channel) || !FMath::IsNearlyEqual(Input,Read(Channel)*100.f,.0001f))
						Edit(Caption,[&]{Change(Channel,Input*.01f);});
				})]]
		]
	];
}

TSharedRef<SWidget> UTSAVLightPanel::ColorSwatches(bool bAccent)
{
	const auto Swatches=SNew(SHorizontalBox);
	const FLinearColor Colors[]={FLinearColor::White,{1,.59f,.25f},{1,.17f,.02f},{1,.01f,.015f},{1,.025f,.35f},
		{.44f,.045f,1},{.03f,.20f,1},{.015f,.82f,1},{.02f,1,.16f}};
	const TCHAR* Names[]={TEXT("White"),TEXT("Warm white"),TEXT("Amber"),TEXT("Red"),TEXT("Rose"),TEXT("Violet"),TEXT("Blue"),TEXT("Cyan"),TEXT("Green")};
	for (int32 I=0; I<UE_ARRAY_COUNT(Colors); ++I)
	{
		const FLinearColor Tint=Colors[I];
		Swatches->AddSlot().FillWidth(1).Padding(1)
		[
			SNew(SBox).HeightOverride(27)
			[
				SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Tint).IsFocusable(false)
				.ToolTipText(FText::FromString(Names[I]))
				.OnClicked_Lambda([this,Tint,bAccent]
				{
					if (bAccent) SetAccent(Tint);
					else Edit(TEXT("Light color"),[&]{Color(Tint);});
					return FReply::Handled();
				})
			]
		];
	}
	return Swatches;
}

TSharedRef<SWidget> UTSAVLightPanel::LookPage()
{
	using namespace TSAVLightPanelUI;
	const auto Body=SNew(SVerticalBox);
	auto Fader=[&](const FString& Caption, FName Key)
	{
		Body->AddSlot().AutoHeight()[Slider(Caption,Key)];
	};
	Body->AddSlot().AutoHeight().Padding(0,2,0,4)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).Padding(0,0,2,0)
		[Button(TEXT("Blackout"),[this]{ Edit(TEXT("Blackout"),[this]{ Change(TEXT("Dimmer"),0); }); })]
		+ SHorizontalBox::Slot().FillWidth(1).Padding(2,0,0,0)
		[Button(TEXT("Full"),[this]{ Edit(TEXT("Full light"),[this]{ Change(TEXT("Dimmer"),1); }); })]
	];
	Fader(TEXT("Intensity"),TEXT("Dimmer"));
	// Keep these shortcuts out of mixed selections so a wall reset cannot
	// change the position of a truss fixture.
	auto UplightPosition=[this](const FString& Caption, float Tilt)
	{
		return Button(Caption,[this,Tilt]
		{
			Edit(TEXT("Uplight position"),[this,Tilt]
			{
				Change(TEXT("Pan"),.5f);
				Change(TEXT("Tilt"),Tilt);
			});
		},[this,Tilt]
		{
			return !Mixed(TEXT("Pan")) && !Mixed(TEXT("Tilt")) && FMath::IsNearlyEqual(Read(TEXT("Pan")),.5f,.0001f)
				&& FMath::IsNearlyEqual(Read(TEXT("Tilt")),Tilt,.0001f);
		});
	};
	Body->AddSlot().AutoHeight().Padding(0,2,0,4)
	[SNew(SHorizontalBox).Visibility_Lambda([this]
	{
		for (const auto& Member:Members)
		{
			const auto* Head=Cast<ATSAVDMXFixture>(Member.Get());
			if (!Head || !Head->IsPerimeterMount()) return EVisibility::Collapsed;
		}
		return If(!Members.IsEmpty());
	})
	+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,2,0)[UplightPosition(TEXT("Up  50"),.5f)]
	+SHorizontalBox::Slot().FillWidth(1).Padding(2,0,0,0)[UplightPosition(TEXT("Wall  45"),.45f)]];
	if(bConsole)
	{
		Body->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([this]{return If(PanReference.IsValid());})[Slider(TEXT("Pan"),TEXT("Pan"))]];
		Body->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([this]{return If(TiltReference.IsValid());})[Slider(TEXT("Tilt"),TEXT("Tilt"))]];
	}
	Body->AddSlot().AutoHeight()
	[
		SNew(SVerticalBox).Visibility_Lambda([this]{ return If(Fixture.IsValid() || SpotReference.IsValid()); })
		+ SVerticalBox::Slot().AutoHeight()[Slider(TEXT("Zoom"),TEXT("Zoom"))]
		+ SVerticalBox::Slot().AutoHeight()[Slider(TEXT("Focus"),TEXT("Focus"))]
	];
	Body->AddSlot().AutoHeight().Padding(0,8,0,5)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)[Label(TEXT("COLOR"),Mint,10,true)]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(70).HeightOverride(12)
			[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor_Lambda([this]{ return FSlateColor(FLinearColor(Read(TEXT("Red")),Read(TEXT("Green")),Read(TEXT("Blue")))); })]
		]
	];
	Body->AddSlot().AutoHeight().Padding(0,0,0,4)[ColorSwatches(false)];
	Fader(TEXT("Red"),TEXT("Red"));
	Fader(TEXT("Green"),TEXT("Green"));
	Fader(TEXT("Blue"),TEXT("Blue"));
	const auto Optics=SNew(SVerticalBox).Visibility_Lambda([this]{ return If(Fixture.IsValid()); });
	Optics->AddSlot().AutoHeight().Padding(0,9,0,4)[Label(TEXT("GOBO WHEEL"),Mint,10,true)];
	const TCHAR* Gobos[]={TEXT("Open"),TEXT("Stripes"),TEXT("Star"),TEXT("Dots"),TEXT("Spiral")};
	for (int32 Y=0; Y<2; ++Y)
	{
		auto Row=SNew(SHorizontalBox);
		for (int32 X=0; X<3; ++X)
		{
			const int32 Index=Y*3+X;
			if (Index<5)
			{
				Row->AddSlot().FillWidth(1).Padding(1)
				[
					Button(Gobos[Index],[this,Index]
					{
						Edit(TEXT("Gobo pattern"),[&]{ Change(TEXT("Gobo"),.25f*Index); });
					},[this,Index]{return !Mixed(TEXT("Gobo")) && Fixture.IsValid() && !Fixture->FindCustomGobo(Read(TEXT("Gobo"))) && FMath::FloorToInt(Read(TEXT("Gobo"))*4.99f)==Index;})
				];
			}
			else Row->AddSlot().FillWidth(1).Padding(1)
			[Button(TEXT("Stop spin"),[this]{ Edit(TEXT("Stop spin"),[&]{ Change(TEXT("GoboSpin"),.5f); }); })];
		}
		Optics->AddSlot().AutoHeight()[Row];
	}
	Optics->AddSlot().AutoHeight().Padding(0,5)[FixtureCustomizations()];
	Optics->AddSlot().AutoHeight().Padding(0,3,0,0)[Slider(TEXT("Rotation"),TEXT("GoboRotation"))];
	Optics->AddSlot().AutoHeight()[Slider(TEXT("Spin"),TEXT("GoboSpin"))];
	Optics->AddSlot().AutoHeight()[Slider(TEXT("Iris"),TEXT("Iris"))];
	Optics->AddSlot().AutoHeight()[Slider(TEXT("Prism"),TEXT("Prism"))];
	Optics->AddSlot().AutoHeight()[Slider(TEXT("Frost"),TEXT("Frost"))];
	if(!bConsole)
	{
		Optics->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([this]{return If(PanReference.IsValid());})[Slider(TEXT("Pan"),TEXT("Pan"))]];
		Optics->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([this]{return If(TiltReference.IsValid());})[Slider(TEXT("Tilt"),TEXT("Tilt"))]];
	}
	Optics->AddSlot().AutoHeight().Padding(0,8,0,4)
	[
		Button(TEXT(""),[this]{bMore=!bMore;},[this]{return bMore;},[this]{
			return FText::FromString(bMore?TEXT("Hide extra optics"):TEXT("More color, shutter and framing"));
		})
	];
	auto Extras=SNew(SVerticalBox).Visibility_Lambda([this]{return If(bMore);});
	const TCHAR* Keys[]={TEXT("Shutter"),TEXT("Strobe"),TEXT("Cyan"),TEXT("Magenta"),TEXT("Yellow"),TEXT("CTO"),TEXT("ColorWheel"),
		TEXT("ColorAdd_W"),TEXT("ColorAdd_A"),TEXT("ColorAdd_WW"),TEXT("ColorAdd_CW"),TEXT("PrismRotation"),
		TEXT("BladeTop"),TEXT("BladeBottom"),TEXT("BladeLeft"),TEXT("BladeRight")};
	const TCHAR* Titles[]={TEXT("Shutter"),TEXT("Strobe"),TEXT("Cyan"),TEXT("Magenta"),TEXT("Yellow"),TEXT("CTO"),TEXT("Wheel"),
		TEXT("White"),TEXT("Amber"),TEXT("Warm W"),TEXT("Cool W"),TEXT("Prism rot"),TEXT("Top"),TEXT("Bottom"),TEXT("Left"),TEXT("Right")};
	static_assert(UE_ARRAY_COUNT(Keys)==UE_ARRAY_COUNT(Titles));
	for(int32 I=0;I<UE_ARRAY_COUNT(Keys);++I)
	{
		if(I==12)Extras->AddSlot().AutoHeight().Padding(0,6,0,2)[Label(TEXT("FRAMING BLADES"),Mint,10,true)];
		Extras->AddSlot().AutoHeight()[Slider(Titles[I],Keys[I])];
	}
	Optics->AddSlot().AutoHeight()[Extras];
	Optics->AddSlot().AutoHeight().Padding(0,5)[Label(TEXT("Optics are visual approximations. Cues or live DMX can change the underlying look."))];
	Body->AddSlot().AutoHeight()[Optics];
	return Body;
}


TSharedRef<SWidget> UTSAVLightPanel::EffectsPage()
{
	using namespace TSAVLightPanelUI;
	auto Body=SNew(SVerticalBox);
	Body->AddSlot().AutoHeight().Padding(0,4)[Label(TEXT("QUICK EFFECTS"),Mint,10,true)];
	const TCHAR* Quick[]={TEXT("Circle"),TEXT("Breathe"),TEXT("Rainbow"),TEXT("Gobo chase"),TEXT("Color flick"),TEXT("Color fade")};
	for (int32 Y=0; Y<UE_ARRAY_COUNT(Quick)/2; ++Y)
	{
		auto Row=SNew(SHorizontalBox);
		for (int32 X=0; X<2; ++X)
		{
			const int32 Index=Y*2+X;
			Row->AddSlot().FillWidth(1).Padding(1)
			[
				SNew(SBox).IsEnabled_Lambda([this,Index]
				{
					return Index!=0 || bCircle;
				})
				[Button(Quick[Index],[this,Index]{Preset(Index+1);})]
			];
		}
		Body->AddSlot().AutoHeight()[Row];
	}
	Body->AddSlot().AutoHeight().Padding(0,11,0,5)[Label(TEXT("1   CHOOSE WHAT CHANGES"),Mint,10,true)];
	for (int32 Y=0; Y<2; ++Y)
	{
		auto Row=SNew(SHorizontalBox);
		for (int32 X=0; X<3; ++X)
		{
			const int32 Index=Y*3+X;
			Row->AddSlot().FillWidth(1).Padding(1)
			[
				SNew(SBox).IsEnabled_Lambda([this,Index]
				{
					return CanUseLane(Index);
				})
				[Button(Lanes[Index],[this,Index]{Lane=Index; LinkedLane=INDEX_NONE; Tap.Reset();},[this,Index]{return Lane==Index;})]
			];
		}
		Body->AddSlot().AutoHeight()[Row];
	}
	Body->AddSlot().AutoHeight().Padding(0,11,0,5)[Label(TEXT("2   CHOOSE A WAVE"),Mint,10,true)];
	for (int32 Y=0; Y<UE_ARRAY_COUNT(Waves)/3; ++Y)
	{
		auto Row=SNew(SHorizontalBox).Visibility_Lambda([this,Y]{return If(Y<2 || Lane==ColorLane);});
		for (int32 X=0; X<3; ++X)
		{
			const int32 Index=Y*3+X;
			Row->AddSlot().FillWidth(1).Padding(1)
			[Button(Waves[Index],[this,Index]{SetWave(Index);},[this,Index]{return Motion(Lane).Wave==Index;})];
		}
		Body->AddSlot().AutoHeight()[Row];
	}
	Body->AddSlot().AutoHeight().Padding(0,5,0,0)
	[
		SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted).AutoWrapText(true)
		.Visibility_Lambda([this]{return If(Lane==ColorLane && Motion(Lane).Wave>=TSAVColorWave::Flick);})
		.Text_Lambda([this]
		{
			switch(Motion(ColorLane).Wave)
			{
				case TSAVColorWave::Flick: return FText::FromString(TEXT("Snap to the accent once per beat, then return to the base color."));
				case TSAVColorWave::DoubleFlick: return FText::FromString(TEXT("Two quick accents per beat. Width sets their combined time."));
				case TSAVColorWave::Decay: return FText::FromString(TEXT("Hit the accent on the beat and fade back to the base color."));
				case TSAVColorWave::Crossfade: return FText::FromString(TEXT("Blend from the base color to the accent and back over one beat."));
				case TSAVColorWave::Steps: return FText::FromString(TEXT("Step through six hues per beat. Lower BPM for slower changes."));
				case TSAVColorWave::Shuffle: return FText::FromString(TEXT("Jump to a different hue on each beat. The sequence repeats on replay."));
				default: return FText::GetEmpty();
			}
		})
	];
	Body->AddSlot().AutoHeight().Padding(0,6,0,0)
	[
		SNew(SVerticalBox).Visibility_Lambda([this]{return If(Lane==ColorLane && TSAVColorWave::UsesAccent(Motion(Lane).Wave));})
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("ACCENT"),Mint,10,true)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)
			[SNew(SBox).WidthOverride(42).HeightOverride(14)
				[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([this]{return FSlateColor(Motion(ColorLane).Accent);})]]
			+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Copy base RGB"),[this]
			{
				SetAccent(FLinearColor(Read(TEXT("Red")),Read(TEXT("Green")),Read(TEXT("Blue"))));
			})]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,3)[ColorSwatches(true)]
		+ SVerticalBox::Slot().AutoHeight()
		[SNew(SBox).Visibility_Lambda([this]{return If(TSAVColorWave::UsesWidth(Motion(ColorLane).Wave));})
			[Slider(TEXT("Width"),TEXT("Width"))]]
	];
	Body->AddSlot().AutoHeight().Padding(0,11,0,5)[Label(TEXT("3   SET THE BEAT"),Mint,10,true)];
	Body->AddSlot().AutoHeight().Padding(0,2)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).Padding(1)
		[
			SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).IsFocusable(false).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.ClickMethod(EButtonClickMethod::MouseDown).ButtonColorAndOpacity(Mint).ContentPadding(FMargin(4,6))
			.OnClicked_Lambda([this]{TapTempo(FPlatformTime::Seconds());return FReply::Handled();})
			[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Ink).Text_Lambda([this]
			{
				return FText::FromString(Tap.Waiting(FPlatformTime::Seconds())?TEXT("Tap again"):TEXT("Tap BPM"));
			})]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2,0)
		[
			SNew(SBox).WidthOverride(76)
			[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<float>>()).MinValue(1.f).MaxValue(FTSAVTapTempo::MaxBPM)
				.MinFractionalDigits(0).MaxFractionalDigits(2).AllowSpin(false)
				.UndeterminedString(FText::FromString(TEXT("Mixed")))
				.Value_Lambda([this]()->TOptional<float>{
					return Mixed(TEXT("Rate"))?TOptional<float>():TOptional<float>(FTSAVTapTempo::BPM(Motion(Lane).Seconds));
				})
				.OnUndeterminedValueCommitted_Lambda([this](FText Text,ETextCommit::Type How)
				{
					TSAVCalc::FExpression Formula;
					if(How==ETextCommit::OnCleared || (IsDraggingFader() && How!=ETextCommit::OnEnter) || !TSAVCalc::Parse(Text.ToString(),Formula))return;
					Tap.Reset();
					SetTempo(1.f,0,&Formula);
				})
				.OnValueCommitted_Lambda([this](float BPM,ETextCommit::Type Commit)
				{
					if(Commit!=ETextCommit::OnCleared && (!IsDraggingFader() || Commit==ETextCommit::OnEnter)){Tap.Reset();SetTempo(BPM);}
				})]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(1)[Button(TEXT("/ 2"),[this]{SetTempo(.5f*FTSAVTapTempo::BPM(Motion(Lane).Seconds));})]
		+ SHorizontalBox::Slot().AutoWidth().Padding(1)[Button(TEXT("x 2"),[this]{SetTempo(2.f*FTSAVTapTempo::BPM(Motion(Lane).Seconds));})]
	];
	Body->AddSlot().AutoHeight().Padding(0,2)
	[
		Button(TEXT(""),[this]{bAllActive=!bAllActive;},[this]{return bAllActive;},[this]
		{
			if(bAllActive)return FText::FromString(TEXT("Timing for all active effects"));
			if(LinkedLane!=INDEX_NONE)return FText::FromString(LinkedLane==1?TEXT("Timing for pan + tilt"):TEXT("Timing for zoom + intensity"));
			return FText::FromString(FString(TEXT("Timing for "))+Lanes[Lane]);
		})
	];
	Body->AddSlot().AutoHeight()[Slider(TEXT("BPM"),TEXT("Rate"))];
	Body->AddSlot().AutoHeight()[Slider(TEXT("Depth"),TEXT("Depth"))];
	Body->AddSlot().AutoHeight()[Slider(TEXT("Phase"),TEXT("Phase"))];
	Body->AddSlot().AutoHeight().Padding(0,4)
	[
		SNew(SVerticalBox).Visibility_Lambda([this]{return If(DMXCount>1);})
		+ SVerticalBox::Slot().AutoHeight().Padding(0,4)[Label(TEXT("4   CHASE THE SELECTION"),Mint,10,true)]
		+ SVerticalBox::Slot().AutoHeight().Padding(1)
		[Button(TEXT(""),[this]{ChaseOrder=(ChaseOrder+1)%3;}, {}, [this]
		{
			return FText::FromString(ChaseOrder==1?TEXT("Order by selection  >"):ChaseOrder==2?TEXT("Order by DMX patch  >"):TEXT("Order across the row  >"));
		})]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).Padding(1)[Button(TEXT("Chase forward"),[this]{Spread(false,1);})]
			+ SHorizontalBox::Slot().FillWidth(1).Padding(1)[Button(TEXT("Chase reverse"),[this]{Spread(false,-1);})]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).Padding(1)[Button(TEXT("Sync wave"),[this]{Spread(false);})]
			+ SHorizontalBox::Slot().FillWidth(1).Padding(1)[Button(TEXT("Fan across row"),[this]{Spread(true);})]
		]
	];
	Body->AddSlot().AutoHeight().Padding(0,7)
	[
		SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Mint).AutoWrapText(true)
		.Text_Lambda([this]
		{
			FString Active;
			for (int32 I=0; I<6; ++I)
			{
				const int32 Wave=Motion(I).Wave;
				if (Wave>0 && Wave<UE_ARRAY_COUNT(Waves))
				{
					const auto Fx=Motion(I);
					Active+=FString::Printf(TEXT("%s%s / %s   %.1f BPM"),Active.IsEmpty()?TEXT(""):TEXT("\n"),Lanes[I],Waves[Wave],FTSAVTapTempo::BPM(Fx.Seconds));
					if(Fx.ChaseCount>1)Active+=FString::Printf(TEXT("   Chase %d/%d"),Fx.ChaseIndex+1,Fx.ChaseCount);
				}
			}
			if(DMXCount>1)return FText::FromString(Active.IsEmpty()?TEXT("Reference fixture has no active effects"):FString(TEXT("Reference fixture\n"))+Active);
			return FText::FromString(Active.IsEmpty()?TEXT("No effects running"):Active);
		})
	];
	Body->AddSlot().AutoHeight()[Button(TEXT("Stop all effects"),[this]{Preset(0);})];
	Body->AddSlot().AutoHeight().Padding(0,8)
	[Label(TEXT("Tap twice or enter 1 to 2500 BPM. A chase moves one fixture per beat. Sync wave ends a chase. High rates can skip steps on screen and on the rig."))];
	return Body;
}

TSharedRef<SWidget> UTSAVLightPanel::AimControls()
{
	using namespace TSAVLightPanelUI;
	const auto Body=SNew(SVerticalBox);
	Body->AddSlot().AutoHeight().Padding(0,0,0,6)
	[
		SNew(SHorizontalBox).Visibility_Lambda([this]{return If(TargetCount>0);})
		+ SHorizontalBox::Slot().FillWidth(1.45f).Padding(0,0,2,0)
		[
			Button(TEXT(""),[this]{ToggleAim(false,bCtrlOnPress,bShiftOnPress);},[this]{return !bAiming || !bRotate;},[this]{
				if (bAiming && !bRotate) return FText::FromString(TEXT("Cancel aim"));
				return FText::FromString(TargetCount>1?FString::Printf(TEXT("Aim %d lights in 3D"),TargetCount):FString(TEXT("Aim in 3D view")));
			},[this]{
				// The panel can be in another native window. Read modifiers on button down there.
				const auto Keys=FSlateApplication::Get().GetModifierKeys();
				bCtrlOnPress=Keys.IsControlDown();
				bShiftOnPress=Keys.IsShiftDown();
			})
		]
		+ SHorizontalBox::Slot().FillWidth(1).Padding(2,0,0,0)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[SNew(SBox).Visibility_Lambda([this]{return If(MovableHead() && AimQueue.IsEmpty());})
				[Button(TEXT("Rotate mount"),[this]{ToggleAim(true);},[this]{return bAiming && bRotate;})]]
			+ SOverlay::Slot()
			[SNew(SBox).Visibility_Lambda([this]{return If(!AimQueue.IsEmpty());})
				[Button(TEXT("Skip fixture"),[this]{AdvanceAim(false);})]]
		]
	];
	Body->AddSlot().AutoHeight().Padding(0,0,0,5)
	[
		SNew(SVerticalBox).Visibility_Lambda([this]{return If(TargetCount>1 && AimQueue.IsEmpty());})
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).Padding(0,0,2,0)
			[Button(TEXT("Even spread"),[this]{bCrossShoot=false;},[this]{return !bCrossShoot;})]
			+ SHorizontalBox::Slot().FillWidth(1).Padding(2,0,0,0)
			[Button(TEXT("Cross-shoot"),[this]{bCrossShoot=true;},[this]{return bCrossShoot;})]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,4,0,0)
		[Label(TEXT("Shift-drag in 3D to aim along a line. Ctrl-click Aim to step from stage right to stage left."))]
	];
	return Body;
}

TSharedRef<SWidget> UTSAVLightPanel::RebuildWidget()
{
	using namespace TSAVLightPanelUI;
	if(bConsole)
	{
		return SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight()[AimControls()]
			+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1).Padding(1)[Button(TEXT("Attributes (%)"),[this]{ShowEffects(false);},[this]{return !bEffects;})]
				+SHorizontalBox::Slot().FillWidth(1).Padding(1)[SNew(SBox).IsEnabled_Lambda([this]{return Fixture.IsValid();})
					[Button(TEXT("Effects"),[this]{ShowEffects(true);},[this]{return bEffects;})]]]
			+SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility_Lambda([this]{return If(!bEffects && EffectsRunning());})
				[Button(TEXT("Stop effects to see base look"),[this]{Preset(0);})]]
			+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Mint)
				.Visibility_Lambda([this]{return If(!Message.IsEmpty());}).Text_Lambda([this]{return FText::FromString(Message);})]
			+SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox).Visibility_Lambda([this]{return If(!bEffects);})
				+SScrollBox::Slot().Padding(0,0,6,0)[LookPage()]]
			+SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox).Visibility_Lambda([this]{return If(bEffects);})
				+SScrollBox::Slot().Padding(0,0,6,0)[EffectsPage()]];
	}
	const auto Head=SNew(SVerticalBox);
	Head->AddSlot().AutoHeight()
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("LIGHT OPTIONS"),Mint,11,true)]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).Visibility(If(!bDocked)).WidthOverride(63)[Button(TEXT("Close"),[this]{Dismiss();})]]
	];
	const auto EditHeader=SNew(SVerticalBox).Visibility_Lambda([this]{return If(Selected.IsValid());});
	EditHeader->AddSlot().AutoHeight().Padding(0,4,0,3)
	[
		SNew(STextBlock).Font(Font(13,true)).AutoWrapText(true).ColorAndOpacity(Paper)
		.Text_Lambda([this]
		{
			const auto* Meta=Selected.IsValid()?Selected->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
			return Meta ? Meta->DisplayName : FText::GetEmpty();
		})
	];
	EditHeader->AddSlot().AutoHeight().Padding(0,0,0,8)
	[
		SNew(STextBlock).Font(Font(10)).AutoWrapText(true).ColorAndOpacity(Muted)
		.Text_Lambda([this]
		{
			const auto* Patch=!Basic.IsValid() && Fixture.IsValid()?Fixture->GetFixturePatch():nullptr;
			if (Patch)
			{
				const int32 First=Patch->GetStartingChannel();
				const FString Mode=Fixture->GDTFModeName.IsEmpty() ? FString::Printf(TEXT("%d ch"),Patch->GetChannelSpan()) : Fixture->GDTFModeName;
				return FText::FromString(FString::Printf(TEXT("U%d.%03d-%03d    /    %s"),Patch->GetUniverseID(),
					First,First+Patch->GetChannelSpan()-1,*Mode));
			}
			return FText::FromString(Basic.IsValid()?TEXT("Room light   /   No DMX patch"):TEXT("Unpatched fixture"));
		})
	];
	EditHeader->AddSlot().AutoHeight()[AimControls()];
	EditHeader->AddSlot().AutoHeight().Padding(0,0,0,5)
	[
		SNew(STextBlock).Visibility_Lambda([this]{return If(Members.Num()>1);})
		.Font(Font(10,true)).AutoWrapText(true).ColorAndOpacity(Mint)
		.Text_Lambda([this]
		{
			return FText::FromString(FString::Printf(TEXT("%d lights    /    Drag mixed faders from center. Each light stops at its own limit."),Members.Num()));
		})
	];
	EditHeader->AddSlot().AutoHeight().Padding(0,0,0,6)
	[
		SNew(SHorizontalBox).Visibility_Lambda([this]{return If(Fixture.IsValid());})
		+ SHorizontalBox::Slot().FillWidth(1).Padding(0,0,2,0)
		[Button(TEXT("Base look"),[this]{ShowEffects(false);},[this]{return !bEffects;})]
		+ SHorizontalBox::Slot().FillWidth(1).Padding(2,0,0,0)
		[Button(TEXT("Effects"),[this]{ShowEffects(true);},[this]{return bEffects;})]
	];
	Head->AddSlot().AutoHeight()[EditHeader];
	Head->AddSlot().AutoHeight().Padding(0,0,0,3)
	[
		SNew(SBox).Visibility_Lambda([this]
		{
			return If(!bEffects && EffectsRunning());
		})
		[Button(TEXT("Stop effects to see base look"),[this]{Preset(0);})]
	];
	Head->AddSlot().AutoHeight().Padding(0,1,0,6)
	[
		SNew(STextBlock).Visibility_Lambda([this]{return If(!Message.IsEmpty());}).Font(Font(10,true)).AutoWrapText(true)
		.ColorAndOpacity(FLinearColor(.99f,.73f,.36f))
		.Text_Lambda([this]{return FText::FromString(Message);})
	];
	Head->AddSlot().AutoHeight().Padding(0,0,0,4)
	[
		SNew(SBox).Visibility_Lambda([this]{return If(!ExportPath.IsEmpty());})
		[Button(TEXT("Open lighting patch folder"),[this]
		{
			if (!ExportPath.IsEmpty()) FPlatformProcess::ExploreFolder(*FPaths::GetPath(ExportPath));
		})]
	];
	// The inspector owns its scroll area. Let the entire page participate in that
	// layout so every control, including the last effects row, stays reachable.
	if(bDocked)
	{
		Head->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([this]{return If(Selected.IsValid() && !bEffects);})[LookPage()]];
		Head->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([this]{return If(Selected.IsValid() && bEffects);})[EffectsPage()]];
	}
	else
	{
		Head->AddSlot().FillHeight(1)
		[
			SNew(SScrollBox).Visibility_Lambda([this]{return If(Selected.IsValid() && !bEffects);})
			+ SScrollBox::Slot().Padding(0,0,4,5)[LookPage()]
		];
		Head->AddSlot().FillHeight(1)
		[
			SNew(SScrollBox).Visibility_Lambda([this]{return If(Selected.IsValid() && bEffects);})
			+ SScrollBox::Slot().Padding(0,0,4,5)[EffectsPage()]
		];
	}
	Head->AddSlot().AutoHeight().Padding(0,6,0,0)
	[
		Button(TEXT("Export full lighting patch (CSV)"),[this]
		{
			if (auto* PC=Cast<ATSAVPlayerController>(GetOwningPlayer())) PC->ExportLightingPatch();
		})
	];
	if(bDocked)
	{
		return SNew(SBorder).Padding(FMargin(14,10)).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(.012f,.027f,.046f,1))[Head];
	}
	return SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(250,99,300,0)
		[
			SNew(SBorder).Padding(FMargin(13,7)).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(Ink)
			.Visibility_Lambda([this]{return bAiming ? EVisibility::HitTestInvisible : EVisibility::Collapsed;})
			[SNew(STextBlock).Text_Lambda([this]{return AimHint();}).Font(Font(11,true)).ColorAndOpacity(Mint).AutoWrapText(true)]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Fill).Padding(0,43,0,31)
		[
			SNew(SBox).WidthOverride(300)
			[
				SNew(SBorder).Padding(FMargin(13,12)).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(.012f,.027f,.046f,1))[Head]
			]
		];
}


#if !UE_BUILD_SHIPPING
bool UTSAVLightPanel::CheckGroupControls(ATSAVDMXFixture* Peer, ATSAVDMXFixture* Locked, ATSAVBasicLight* Spot)
{
	auto* First=Fixture.Get();
	auto* Commands=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	if(!First || !Commands || !Peer || !Spot || !Locked || !IsOpen() || Members.Num()!=3 || DMXCount!=2)return false;
	const FString PrimaryState=First->CaptureTSAVState(), PeerState=Peer->CaptureTSAVState(), SpotState=Spot->CaptureTSAVState();
	const FString LockedState=Locked->CaptureTSAVState();
	const float OldFirst=First->GetPreviewChannel(TEXT("Dimmer"));
	const float OldPeer=Peer->GetPreviewChannel(TEXT("Dimmer"));
	const float OldSpot=Spot->Read(TEXT("Dimmer"));
	auto Close=[](float A,float B){return FMath::IsNearlyEqual(A,B,.0001f);};
	auto Shared=[&](FName Key,float V)
	{
		return Close(First->GetPreviewChannel(Key),V) && Close(Peer->GetPreviewChannel(Key),V) && Close(Spot->Read(Key),V);
	};
	auto Seed=[](ATSAVDMXFixture* Head,FName Key,float Value)
	{
		FDMXNormalizedAttributeValueMap Values;
		Values.Map.Add(FDMXAttributeName(Key),Value);
		Head->ApplyAttributeValues(Values,true);
	};
	const FName Level(TEXT("Dimmer"));
	Seed(First,Level,1.f);
	Seed(Peer,Level,.7f);
	Spot->Set(Level,.1f);
	auto CheckLevel=[&](float A,float B,float C)
	{
		return Close(First->GetPreviewChannel(Level),A) && Close(Peer->GetPreviewChannel(Level),B) && Close(Spot->Read(Level),C);
	};
	if(!Close(FaderPosition(Level),.5f))return false;
	TSAVCalc::FExpression Formula;
	if(!TSAVCalc::Parse(TEXT("*=1.5"),Formula))return false;
	Edit(TEXT("Mixed percentage"),[&]{Change(Level,0,nullptr,&Formula);});
	if(!CheckLevel(1.f,1.f,.15f) || !Commands->Undo() || !CheckLevel(1.f,.7f,.1f))return false;
	BeginFader(TEXT("Mixed intensity"),Level);
	MoveFader(Level,.7f);
	if(!CheckLevel(1.f,1.f,.5f))return false;
	MoveFader(Level,1.f);
	if(!Shared(Level,1.f))return false;
	MoveFader(Level,.5f);
	if(!CheckLevel(1.f,.7f,.1f))return false;
	MoveFader(Level,.4f);
	Finish();
	// Touch release can dispatch a final sample and a second capture-end.
	MoveFader(Level,1.f);
	Finish();
	if(!CheckLevel(.8f,.5f,0.f) || !Commands->Undo() || !CheckLevel(1.f,.7f,.1f)
		|| !Commands->Redo() || !CheckLevel(.8f,.5f,0.f))return false;
	BeginFader(TEXT("Second mixed intensity"),Level);
	MoveFader(Level,.55f);
	Edit(TEXT("Override mixed fader"),[&]{Change(Level,.6f);});
	MoveFader(Level,.9f);
	if(!Shared(Level,.6f) || IsDraggingFader() || !Commands->Undo() || !CheckLevel(.9f,.6f,.1f))return false;
	Seed(First,Level,OldFirst); Seed(Peer,Level,OldPeer); Spot->Set(Level,OldSpot);
	// Absolute entries and presets still match the selection.
	Begin(TEXT("Group intensity"));
	Change(TEXT("Dimmer"),.183f);
	if(!Shared(TEXT("Dimmer"),.183f))return false;
	Begin(TEXT("Group intensity"));
	Change(TEXT("Dimmer"),.347f);
	Finish();
	if(!Shared(TEXT("Dimmer"),.347f) || !Commands->Undo() || !Close(First->GetPreviewChannel(TEXT("Dimmer")),OldFirst)
		|| !Close(Peer->GetPreviewChannel(TEXT("Dimmer")),OldPeer) || !Close(Spot->Read(TEXT("Dimmer")),OldSpot)
		|| !Commands->Redo() || !Shared(TEXT("Dimmer"),.347f))return false;
	Spot->Set(TEXT("Blue"),.157f);
	const float Blue=First->GetPreviewChannel(TEXT("Blue"));
	if(!Mixed(TEXT("Blue")))return false;
	Edit(TEXT("Group red"),[&]{Change(TEXT("Red"),.62f);});
	if(!Shared(TEXT("Red"),.62f) || Mixed(TEXT("Red")) || !Close(First->GetPreviewChannel(TEXT("Blue")),Blue) || !Close(Spot->Read(TEXT("Blue")),.157f))return false;
	Edit(TEXT("Group color"),[&]{Color(FLinearColor(.71f,.55f,.41f));});
	if(!Shared(TEXT("Green"),.55f) || !Shared(TEXT("Blue"),.41f))return false;
	for(FName Key:{TEXT("Red"),TEXT("Green"),TEXT("Blue"),TEXT("Zoom"),TEXT("Focus"),TEXT("Gobo"),TEXT("GoboRotation"),TEXT("GoboSpin"),TEXT("Pan"),TEXT("Tilt"),
		TEXT("Iris"),TEXT("Prism"),TEXT("Frost"),TEXT("PrismRotation"),TEXT("Shutter"),TEXT("Strobe"),TEXT("Cyan"),
		TEXT("Magenta"),TEXT("Yellow"),TEXT("CTO"),TEXT("ColorWheel"),TEXT("ColorAdd_W"),TEXT("ColorAdd_A"),
		TEXT("ColorAdd_WW"),TEXT("ColorAdd_CW"),TEXT("BladeTop"),TEXT("BladeBottom"),TEXT("BladeLeft"),TEXT("BladeRight")})
	{
		if(TSAVLightPanelUI::Supports(First,Key,Lane) && TSAVLightPanelUI::Supports(Peer,Key,Lane))
		{
			Seed(First,Key,.12f); Seed(Peer,Key,.9f);
			BeginFader(TEXT("Mixed optics"),Key);
			MoveFader(Key,.625f);
			Finish();
			if(!Close(First->GetPreviewChannel(Key),.37f) || !Close(Peer->GetPreviewChannel(Key),1.f))
			{
				UE_LOG(LogTemp,Error,TEXT("TSAV_MIXED_FADER_FAIL %s"),*Key.ToString());
				return false;
			}
		}
		Edit(TEXT("Group optics"),[&]{Change(Key,.371f);});
		for(auto* Head:{First,Peer})
			if(TSAVLightPanelUI::Supports(Head,Key,Lane) && !Close(Head->GetPreviewChannel(Key),.371f))
			{
				UE_LOG(LogTemp,Error,TEXT("TSAV_GROUP_LOOK_FAIL %s"),*Key.ToString());
				return false;
			}
		if((Key==TEXT("Zoom") || Key==TEXT("Focus")) && !Close(Spot->Read(Key),.371f))return false;
	}
	for(int32 I=1;I<=4;++I)Preset(I);
	Lane=3;
	SetWave(2);
	for(FName Key:{TEXT("Depth"),TEXT("Rate"),TEXT("Phase"),TEXT("Width")})
	{
		auto& A=First->PreviewEffects[Lane];
		auto& B=Peer->PreviewEffects[Lane];
		A.Depth=A.Width=A.Phase=.2f; A.Seconds=1.f;
		B.Depth=B.Width=B.Phase=.7f; B.Seconds=.5f;
		const float StartA=TSAVLightPanelUI::ValueOf(First,Key,Lane);
		const float StartB=TSAVLightPanelUI::ValueOf(Peer,Key,Lane);
		BeginFader(TEXT("Mixed effects"),Key);
		MoveFader(Key,.55f);
		Finish();
		if(!Close(TSAVLightPanelUI::ValueOf(First,Key,Lane),StartA+.1f) || !Close(TSAVLightPanelUI::ValueOf(Peer,Key,Lane),StartB+.1f))return false;
	}
	UE_LOG(LogTemp,Display,TEXT("TSAV_MIXED_FADERS_PASS bounds=2 reverse=1 recapture=1 undo=1 redo=1 optics=1 effects=4"));
	Edit(TEXT("Group timing"),[&]{Change(TEXT("Depth"),.23f);Change(TEXT("Rate"),FMath::Loge(60.f/6.4f)/FMath::Loge(FTSAVTapTempo::MaxBPM));Change(TEXT("Phase"),.18f);});
	for(auto* Head:{First,Peer})
	{
		if(Head->PreviewEffects.Num()!=6)return false;
		const auto& Fx=Head->PreviewEffects[Lane];
		if(Fx.Wave!=2 || !Close(Fx.Depth,.23f) || !Close(Fx.Seconds,6.4f) || !Close(Fx.Phase,.18f))return false;
	}
	Spread(true);
	if(!Mixed(TEXT("Phase")) || !Close(FMath::Abs(First->PreviewEffects[Lane].Phase-Peer->PreviewEffects[Lane].Phase),.5f))return false;
	Spread(false);
	if(Mixed(TEXT("Phase")))return false;
	// Reproduce four taps, a double click, a pause and a new tempo.
	bAllActive=true;
	Tap.Reset();
	TapTempo(1);TapTempo(1.49);TapTempo(1.50);TapTempo(2.01);TapTempo(2.5);
	if(!Close(Motion(3).Seconds,.5f) || Tap.CurrentBeat()!=3)return false;
	TapTempo(7);if(!Close(Motion(3).Seconds,.5f))return false;
	TapTempo(7.75);if(!Close(Motion(3).Seconds,.75f))return false;
	SetTempo(9000);
	ChaseOrder=2;
	Spread(false,1);
	auto Chasing=[&](int32 Index)
	{
		for(int32 I=0;I<6;++I)
		{
			const auto& A=First->PreviewEffects[I];
			const auto& B=Peer->PreviewEffects[I];
			if(A.ChaseCount!=2 || B.ChaseCount!=2 || A.ChaseIndex!=Index || B.ChaseIndex!=1-Index ||
				!Close(A.Seconds,.024f) || !Close(B.Seconds,.024f))return false;
		}
		return true;
	};
	const int32 Step=First->PreviewEffects[3].ChaseIndex;
	if(!Chasing(Step))return false;
	// Continued taps must progress through a running chase, even past the tap averaging window.
	Tap.Reset();
	Edit(TEXT("Pulse test"),[&]{Change(TEXT("Depth"),1.f);});
	SetWave(3);
	for(int32 N=0;N<7;++N)
	{
		TapTempo(20.+.5*N);
		if(!N)continue;
		for(auto* Head:{First,Peer})
		{
			const float Expected=Head->PreviewEffects[3].ChaseIndex==N%2 ? .347f : 0.f;
			if(!Close(Head->LastDimmerValue,Expected))return false;
		}
	}
	SetWave(2);
	Edit(TEXT("Reset depth"),[&]{Change(TEXT("Depth"),.23f);});
	SetTempo(2500.f);
	Tap.Reset();
	auto OnBeat=[&](int32 Expected)
	{
		for(auto* Head:{First,Peer})
		{
			// Check the moving values between beat boundaries independently of the saved base look.
			Head->SetOpticsTime((Expected+.125f)*.024f);
			const bool bActive=Head->PreviewEffects[3].ChaseIndex==Expected;
			const auto Frame=Head->GetLiveDMXValues();
			const auto Original=Head->GetAttributeValues();
			auto Changed=[&](FName Attribute)
			{
				const FDMXAttributeName Key(Attribute);
				return !Close(Frame.Map.FindRef(Key),Original.Map.FindRef(Key));
			};
			const bool bColorChanged=Changed(Head->RedAttribute) || Changed(Head->GreenAttribute) || Changed(Head->BlueAttribute);
			if(Changed(Head->PanAttribute)!=bActive || Changed(Head->TiltAttribute)!=bActive || Changed(Head->ZoomAttribute)!=bActive ||
				bColorChanged!=bActive || Changed(TEXT("Gobo"))!=bActive)return false;
			Head->SetOpticsTime((Expected+.5f)*.024f);
			const float Base=Head->GetPreviewChannel(TEXT("Dimmer"));
			const float ExpectedLevel=Base*(Head->PreviewEffects[3].ChaseIndex==Expected ? 1.f : .77f);
			const float Live=Head->GetLiveDMXValues().Map.FindRef(FDMXAttributeName(Head->DimmerAttribute));
			if(!Close(Base,.347f) || !Close(Live,ExpectedLevel) || !Close(Head->LastDimmerValue,Live))return false;
		}
		return true;
	};
	if(!OnBeat(0) || !OnBeat(1))return false;
	Spread(false,-1);
	if(!Chasing(1-Step) || !OnBeat(0) || !OnBeat(1))return false;
	if(!Commands->Undo() || !Chasing(Step) || !Commands->Redo() || !Chasing(1-Step))return false;
	Spread(false);
	for(const auto& Fx:First->PreviewEffects)if(Fx.ChaseCount!=1 || Fx.ChaseIndex!=0)return false;
	bAllActive=false;
	ChaseOrder=0;
	Preset(1);
	Spread(false,1);
	if(Motion(0).ChaseCount!=2 || Motion(1).ChaseCount!=2 || !Close(Motion(1).Phase,.25f))return false;
	UE_LOG(LogTemp,Display,TEXT("TSAV_CHASE_PASS tap=120 followup=80 max=2500 lanes=6 reverse=1 undo=1 live=1 paired=1 outputLanes=6"));
	// Sample the same cooked values used by the preview and live feed. No physical output is enabled.
	Preset(5);
	if(Lane!=TSAVLightPanelUI::ColorLane || Motion(Lane).Wave!=TSAVColorWave::Flick)return false;
	Edit(TEXT("Red base"),[&]{Color(FLinearColor::Red);});
	SetAccent(FLinearColor::Blue);
	SetTempo(60.f);
	Edit(TEXT("Flick width"),[&]{Change(TEXT("Width"),.25f);});
	if(!Commands->Undo() || !Close(Motion(Lane).Width,.2f) || !Commands->Redo() || !Close(Motion(Lane).Width,.25f))return false;
	auto RGBAt=[](ATSAVDMXFixture* Head,float Seconds)
	{
		Head->SetOpticsTime(Seconds);
		const auto Frame=Head->GetLiveDMXValues();
		auto V=[&](FName Key){return Frame.Map.FindRef(FDMXAttributeName(Key));};
		return FLinearColor(V(Head->RedAttribute),V(Head->GreenAttribute),V(Head->BlueAttribute));
	};
	for(auto* Head:{First,Peer})
	{
		if(!RGBAt(Head,.2f).Equals(FLinearColor::Blue) || !RGBAt(Head,.3f).Equals(FLinearColor::Red) ||
			!Close(Head->GetPreviewChannel(TEXT("Red")),1.f))return false;
	}
	SetWave(TSAVColorWave::DoubleFlick);
	if(!RGBAt(First,.05f).Equals(FLinearColor::Blue) || !RGBAt(First,.2f).Equals(FLinearColor::Red) ||
		!RGBAt(First,.55f).Equals(FLinearColor::Blue))return false;
	SetWave(TSAVColorWave::Decay);
	if(!RGBAt(First,.125f).Equals(FLinearColor(.5f,0.f,.5f)) || !RGBAt(First,.3f).Equals(FLinearColor::Red))return false;
	Preset(6);
	if(!RGBAt(First,0.f).Equals(FLinearColor::Red) || !RGBAt(First,1.5f).Equals(FLinearColor::Blue))return false;
	SetTempo(60.f);
	SetWave(TSAVColorWave::Steps);
	if(!RGBAt(First,.2f).Equals(FLinearColor(1.f,1.f,0.f)) || !RGBAt(First,.55f).Equals(FLinearColor(0.f,1.f,1.f)))return false;
	SetWave(TSAVColorWave::Shuffle);
	const auto Hue=RGBAt(First,.1f);
	if(!RGBAt(First,.9f).Equals(Hue) || RGBAt(First,1.1f).Equals(Hue) || !RGBAt(Peer,.1f).Equals(Hue))return false;
	SetWave(3);
	if(!RGBAt(First,.1f).Equals(FLinearColor(0.f,1.f,1.f)) || !RGBAt(First,.75f).Equals(FLinearColor::Red))return false;
	UE_LOG(LogTemp,Display,TEXT("TSAV_COLOR_EFFECTS_PASS modes=6 base=1 accent=1 width=1 group=1 undo=1 legacy=1"));
	Preset(0);
	if(EffectsRunning() || !First->PreviewEffects.IsEmpty() || !Peer->PreviewEffects.IsEmpty() || LockedState!=Locked->CaptureTSAVState())return false;
	// A selected basic lamp must not hide DMX controls for the other lights.
	Select(Spot);
	if(!Fixture.IsValid() || !CanUseLane(3) || Members.Num()!=3)return false;
	Edit(TEXT("Mixed primary"),[&]{Change(TEXT("Gobo"),.71f);});
	if(!Close(First->GetPreviewChannel(TEXT("Gobo")),.71f) || !Close(Peer->GetPreviewChannel(TEXT("Gobo")),.71f))return false;
	Select(First);
	return First->RestoreTSAVState(PrimaryState) && Peer->RestoreTSAVState(PeerState) && Spot->RestoreTSAVState(SpotState);
}

void UTSAVLightPanel::PreviewChase()
{
	ShowEffects(true);
	Lane=3;
	SetWave(3);
	Tap.Reset();
	TapTempo(1.); TapTempo(1.5); TapTempo(2.);
	Spread(false,1);
}

bool UTSAVLightPanel::CheckControls()
{
	if (!IsOpen() || !Editable() || !Fixture.IsValid()) return false;
	Edit(TEXT("Test light settings"),[this]
	{
		Change(TEXT("Dimmer"),.7f);
		Color(FLinearColor(.1f,.6f,1.f));
		Change(TEXT("Zoom"),.68f);
		Change(TEXT("Focus"),.82f);
		Change(TEXT("Gobo"),.5f);
	});
	if (!FMath::IsNearlyEqual(Read(TEXT("Dimmer")),.7f) || !FMath::IsNearlyEqual(Read(TEXT("Green")),.6f)
		|| !FMath::IsNearlyEqual(Read(TEXT("Zoom")),.68f) || !FMath::IsNearlyEqual(Read(TEXT("Focus")),.82f)
		|| !FMath::IsNearlyEqual(Read(TEXT("Gobo")),.5f)) return false;
	Preset(1);
	Preset(2);
	Preset(3);
	Preset(4);
	if (Fixture->PreviewEffects.Num()!=6) return false;
	for (const auto& Effect : Fixture->PreviewEffects) if (!Effect.Wave) return false;
	Fixture->SetOpticsTime(.75f);
	const float First=Fixture->LastDimmerValue;
	Fixture->SetOpticsTime(2.25f);
	if (FMath::IsNearlyEqual(First,Fixture->LastDimmerValue) || !FMath::IsNearlyEqual(Read(TEXT("Dimmer")),.7f)) return false;
	ToggleAim(false);
	AimAtCursor(FVector(0,113,315),FVector(0,0,-1));
	return !bAiming && Motion(0).Wave==0 && Motion(1).Wave==0 && Motion(2).Wave!=0 && Motion(5).Wave!=0;
}
#endif
