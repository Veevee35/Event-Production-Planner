// Copyright TSAV. All Rights Reserved.
#include "Interaction/TSAVPlayerController.h"

#if !UE_BUILD_SHIPPING
#include "Camera/CameraActor.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "TSAVBlockingPad.h"
#include "TSAVPrevisRuntime.h"
#include "Timeline/TSAVTimeline.h"

// Exercise the same PlayerInput queue and subsequent PlayerTick as live devices.
// The isolated timeline review runs unattended, with all MIDI endpoints disarmed.
bool TSAVCheckBlockingControls(ATSAVPlayerController* Player,int32 Step,FString& Error,bool& bFinished)
{
	struct FSession
	{
		FTSAVTimelineData Original;
		TWeakObjectPtr<AActor> View;
		FTransform Editor, Initial, Mark, Camera;
		double Start=0, FollowTime=0;
		bool bCursor=true;
	};
	static FSession Test;
	bFinished=false;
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
		if (!FTSAVBlockingPad::Verify()) return Fail(TEXT("Controller reader failed simulated input verification"));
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
		return Fail(TEXT("Lost blocking camera, cursor capture or editor position"));
	const FTransform View=Player->GetViewTarget()->GetActorTransform();
	const double CameraDistance=FVector::Distance(View.GetLocation(),
		Show->PerformerPose().GetLocation()+FVector(0,0,94));
	if (Step<=68 && (Player->IsBlockingFreeCamera() || CameraDistance<299. || CameraDistance>391.))
		return Fail(TEXT("Invalid chase camera framing"));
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
	if (Step==64 && (FMath::Abs(Show->Position()-Test.Start)>.001 || !Show->PerformerPose().Equals(Test.Initial,.01)))
		return Fail(TEXT("Rewind failed"));

	// Switch views in one continuous take. Exercise each input independently
	// before operating the camera and performer together.
	if (Step==64 || Step==66) Button(EKeys::R,Step==64);
	if (Step>=68 && (!Show->RecordingMovement() || !Show->Playing() || Show->TakeStart()!=Test.Start))
		return Fail(TEXT("Changing camera interrupted or restarted the take"));
	if (Step==68 || Step==70) Button(EKeys::F,Step==68);
	if (Step>=71 && Step<=94 && !Player->IsBlockingFreeCamera())
		return Fail(TEXT("F did not engage and hold free camera"));
	if (Step==71)
	{
		Test.Mark=Show->PerformerPose();
		Test.Camera=View;
	}
	if (Step==71 || Step==75)
	{
		Button(EKeys::W,Step==71);
		Button(EKeys::E,Step==71);
	}
	if (Step==77)
	{
		if (!View.Equals(Test.Camera,.001)) return Fail(TEXT("Free camera followed the performer"));
		if (Test.Mark.GetLocation().Equals(Show->PerformerPose().GetLocation(),.01) ||
			Test.Mark.Rotator().Equals(Show->PerformerPose().Rotator(),.001))
			return Fail(TEXT("W and E did not walk and turn the performer in free camera"));
		Test.Mark=Show->PerformerPose();
	}
	if (Step==77 || Step==80)
	{
		Button(EKeys::Right,Step==77);
		Button(EKeys::PageUp,Step==77);
		Axis(EKeys::MouseX,Step==77?-22.f:0.f);
	}
	if (Step==82)
	{
		if (!Test.Mark.Equals(Show->PerformerPose(),.001)) return Fail(TEXT("Camera controls moved the performer"));
		if (View.GetLocation().Z<=Test.Camera.GetLocation().Z ||
			FVector::Dist2D(View.GetLocation(),Test.Camera.GetLocation())<.01 ||
			View.Rotator().Equals(Test.Camera.Rotator(),.001))
			return Fail(TEXT("Arrow, Page Up or mouse failed to move the free camera"));
		Test.Camera=View;
	}
	if (Step==84 || Step==88) Button(EKeys::Gamepad_DPad_Left,Step==84);
	if (Step>=84 && Step<=88)
	{
		Axis(EKeys::Gamepad_LeftY,Step<88?-.8f:0.f);
		Axis(EKeys::Gamepad_RightX,Step<88?.5f:0.f);
	}
	if (Step==90)
	{
		if (View.GetLocation().Equals(Test.Camera.GetLocation(),.01) || View.Rotator().Equals(Test.Camera.Rotator(),.001))
			return Fail(TEXT("D-pad and right stick did not move and turn the free camera"));
		const FVector Walk=Test.Mark.InverseTransformPosition(Show->PerformerPose().GetLocation());
		if (Walk.X>=-.001 || !Test.Mark.Rotator().Equals(Show->PerformerPose().Rotator(),.001))
			return Fail(TEXT("Left stick did not walk independently of right-stick look"));
		Test.Camera=View;
	}
	if (Step==90 || Step==93) Button(EKeys::Gamepad_RightShoulder,Step==90);
	if (Step==94)
	{
		if (!View.Equals(Test.Camera,.001) || Test.Mark.Rotator().Equals(Show->PerformerPose().Rotator(),.001))
			return Fail(TEXT("Right bumper did not turn only the performer"));
		Test.Mark=Show->PerformerPose();
		Test.FollowTime=0.;
	}
	if (Step==94 || Step==96) Button(EKeys::Gamepad_RightThumbstick,Step==94);
	if (Step>=98)
	{
		if (Player->IsBlockingFreeCamera()) return Fail(TEXT("Right stick click did not restore follow mode"));
		if (!Show->PerformerPose().Equals(Test.Mark,.001)) return Fail(TEXT("Returning to follow moved the performer"));
		// Use the same clamped time base as the follow blend, independent of render speed.
		Test.FollowTime+=FMath::Clamp(double(Player->GetWorld()->GetDeltaSeconds()),0.,.1);
		if (Test.FollowTime<.35) return true;
		const FVector Target=Test.Mark.GetLocation()+FVector(0,0,94);
		if (CameraDistance<299. || CameraDistance>391. || !View.Rotator().Equals((Target-View.GetLocation()).Rotation(),.01) ||
			FMath::Abs(FMath::FindDeltaAngleDegrees(View.Rotator().Yaw,Test.Mark.Rotator().Yaw))>.01)
			return Fail(TEXT("Follow camera did not return to the performer"));
		Show->EndMovement();
		Show->Seek(Show->Position());
		if (!Show->GetData().Validate() || !Show->PerformerPose().Equals(Test.Mark,.01))
			return Fail(TEXT("Free camera take did not replay the recorded performer pose"));
		Player->EndBlocking(false);
		if (Player->IsBlocking() || Player->IsBlockingFreeCamera() || Show->ControlledId().IsValid() || Show->RecordingMovement() ||
			Player->bShowMouseCursor!=Test.bCursor || Player->GetViewTarget()!=Test.View.Get() ||
			!Test.Editor.Equals(Player->GetPawn()->GetActorTransform(),.01)) return Fail(TEXT("Editor view restoration"));
		Show->Restore(MoveTemp(Test.Original));
		Show->Seek(Test.Start);
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_FREE_CAMERA_PASS independent=1 keyboard=1 gamepad=1 follow=1 recording=1"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_BLOCKING_INPUT_PASS wasd=1 mouse=1 gamepad=1 record=1 discard=1 rewind=1 camera=1"));
		bFinished=true;
	}
	return true;
}
#endif
