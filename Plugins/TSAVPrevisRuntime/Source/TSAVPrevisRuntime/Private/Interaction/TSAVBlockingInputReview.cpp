// Copyright TSAV. All Rights Reserved.
#include "Interaction/TSAVPlayerController.h"

#if !UE_BUILD_SHIPPING
#include "Camera/CameraActor.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "TSAVPrevisRuntime.h"
#include "Timeline/TSAVTimeline.h"

// Exercise the same PlayerInput queue and subsequent PlayerTick as live devices.
// The isolated timeline review runs unattended, with all MIDI endpoints disarmed.
bool TSAVCheckBlockingControls(ATSAVPlayerController* Player,int32 Step,FString& Error)
{
	struct FSession
	{
		FTSAVTimelineData Original;
		TWeakObjectPtr<AActor> View;
		FTransform Editor, Initial, Mark;
		double Start=0;
		bool bCursor=true;
	};
	static FSession Test;
	auto* Show=Player && Player->GetWorld()?Player->GetWorld()->GetSubsystem<UTSAVTimeline>():nullptr;
	auto Fail=[&](const TCHAR* Problem){
		Error=FString::Printf(TEXT("Blocking input step %d / %s"),Step,Problem);
		if (Player) Player->EndBlocking(false);
		return false;
	};
	if (!FApp::IsUnattended() || !Show || !Player->GetPawn() || Show->Armed(true) || Show->Armed(false))
		return Fail(TEXT("Needs an offline test world and an editor pawn"));

	auto Button=[Player](const FKey& Key,bool Down){
		Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,Down?IE_Pressed:IE_Released,Down?1.f:0.f));
	};
	auto Axis=[Player](const FKey& Key,float Value){
		Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Axis,Value,1));
	};

	if (Step==0)
	{
		Test.Original=Show->GetData();
		Test.View=Player->GetViewTarget();
		Test.Start=Show->Position();
		Test.Editor=Player->GetPawn()->GetActorTransform();
		Test.bCursor=Player->bShowMouseCursor;
		const auto& Rows=Test.Original.Performers;
		if (Rows.Num()<2 || !Player->BeginBlocking(Rows[0].Id) || Player->BeginBlocking(Rows[1].Id))
			return Fail(TEXT("Expected one controlled character"));
		Test.Initial=Show->PerformerPose();
	}
	if (!Player->IsBlocking() || Player->bShowMouseCursor || Show->ControlledId()!=Test.Original.Performers[0].Id ||
		!Cast<ACameraActor>(Player->GetViewTarget()) || !Test.Editor.Equals(Player->GetPawn()->GetActorTransform(),.01))
		return Fail(TEXT("Lost follow camera, cursor capture or editor position"));
	const double CameraDistance=FVector::Distance(Player->GetViewTarget()->GetActorLocation(),
		Show->PerformerPose().GetLocation()+FVector(0,0,94));
	if (CameraDistance<299. || CameraDistance>391.) return Fail(TEXT("Invalid chase camera framing"));
	if (Step==3 || Step==5) Button(EKeys::R,Step==3);
	if (Step>=7 && Step<=39 && (!Show->RecordingMovement() || !Show->Playing()))
		return Fail(TEXT("R did not start a sustained take"));

	// Check signed movement in the character's own frame, including a 180-degree start.
	const FKey Directions[]={EKeys::W,EKeys::D,EKeys::S,EKeys::A};
	for (int32 I=0; I<4; ++I)
	{
		const int32 Begin=7+I*4;
		if (Step==Begin)
		{
			Test.Mark=Show->PerformerPose();
			Button(Directions[I],true);
		}
		if (Step==Begin+3)
		{
			Button(Directions[I],false);
			const FVector Delta=Test.Mark.InverseTransformPosition(Show->PerformerPose().GetLocation());
			if ((I%2==0?Delta.X:Delta.Y)*(I<2?1.:-1.)<=.001) return Fail(TEXT("WASD direction"));
		}
	}
	if (Step==23)
	{
		Test.Mark=Show->PerformerPose();
		Axis(EKeys::MouseX,35.f);
		Axis(EKeys::MouseY,-26.f);
	}
	if (Step==24)
	{
		Axis(EKeys::MouseX,0.f);
		Axis(EKeys::MouseY,0.f);
	}
	if (Step==27)
	{
		if (Test.Mark.Rotator().Equals(Show->PerformerPose().Rotator(),.01)) return Fail(TEXT("Mouse yaw"));
		Test.Mark=Show->PerformerPose();
	}
	if (Step>=27 && Step<=38)
	{
		Axis(EKeys::Gamepad_LeftY,Step<38?.85f:0.f);
		Axis(EKeys::Gamepad_RightX,Step<38?-.43f:0.f);
		Axis(EKeys::Gamepad_RightTriggerAxis,Step<38?.45f:0.f);
	}
	if (Step==35 && (Test.Mark.GetLocation().Equals(Show->PerformerPose().GetLocation(),.01) ||
		Test.Mark.Rotator().Equals(Show->PerformerPose().Rotator(),.001))) return Fail(TEXT("Controller thumbsticks"));
	if (Step==40 || Step==42) Button(EKeys::Gamepad_FaceButton_Left,Step==40);
	if (Step==44 && (Show->RecordingMovement() || Show->Playing() || !Show->PerformerPose().Equals(Test.Initial,.01) ||
		!FTSAVTimelineData::StaticStruct()->CompareScriptStruct(&Test.Original,&Show->GetData(),0)))
		return Fail(TEXT("Discard did not restore the take"));
	if (Step==45 || Step==47 || Step==56 || Step==58)
		Button(EKeys::Gamepad_FaceButton_Bottom,Step==45 || Step==56);
	if (Step==48 || Step==54) Button(EKeys::W,Step==48);
	if (Step==53 && (!Show->RecordingMovement() || Show->Position()<=Test.Start)) return Fail(TEXT("Controller record"));
	if (Step==59)
	{
		if (Show->RecordingMovement() || Show->Playing() || !Show->GetData().Validate() ||
			FTSAVTimelineData::StaticStruct()->CompareScriptStruct(&Test.Original,&Show->GetData(),0))
			return Fail(TEXT("Controller punch out"));
	}
	if (Step==60 || Step==62) Button(EKeys::Home,Step==60);
	if (Step==64)
	{
		if (FMath::Abs(Show->Position()-Test.Start)>.001 || !Show->PerformerPose().Equals(Test.Initial,.01))
			return Fail(TEXT("Rewind failed"));
		Player->EndBlocking(false);
		if (Player->IsBlocking() || Show->ControlledId().IsValid() || Show->RecordingMovement() ||
			Player->bShowMouseCursor!=Test.bCursor || Player->GetViewTarget()!=Test.View.Get() ||
			!Test.Editor.Equals(Player->GetPawn()->GetActorTransform(),.01)) return Fail(TEXT("Editor view restoration"));
		Show->Restore(MoveTemp(Test.Original));
		Show->Seek(Test.Start);
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_BLOCKING_INPUT_PASS wasd=1 mouse=1 gamepad=1 record=1 discard=1 rewind=1 camera=1"));
	}
	return true;
}
#endif
