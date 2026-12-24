// Copyright TSAV. All Rights Reserved.
#include "Interaction/TSAVPlayerController.h"

#if !UE_BUILD_SHIPPING
#include "Camera/CameraActor.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "TSAVBlockingBindings.h"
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
		if (!FTSAVBlockingBindings::Verify()) return Fail(TEXT("Blocking control bindings failed verification"));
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
	const bool bDetached=Player->IsBlockingFreeCamera();
	const bool bFlying=Player->IsBlockingControllingCamera();
	if (Step<=68 && (bDetached || bFlying || CameraDistance<299. || CameraDistance>391.))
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

	// Frame a shot, lock it, walk the performer and release the lock. Repeat
	// with the gamepad, keeping the same performer and take throughout.
	if (Step==64 || Step==66) Button(EKeys::R,Step==64);
	if (Step>=68 && (!Show->RecordingMovement() || !Show->Playing() || Show->TakeStart()!=Test.Start))
		return Fail(TEXT("Changing camera interrupted or restarted the take"));
	if (Step==68 || Step==70) Button(EKeys::F,Step==68);
	if (Step==68) Test.Mark=Show->PerformerPose();
	if (Step>=71 && Step<109)
	{
		const bool bPad=Step>=90;
		const int32 Phase=Step-(bPad?90:71);
		if (!bDetached) return Fail(TEXT("Lost free camera while switching control"));
		if (Phase<=6 && !bFlying) return Fail(TEXT("Expected exclusive camera controls"));
		if (Phase>=9 && Phase<=16 && bFlying)
			return Fail(bPad?TEXT("Left stick click failed to lock the camera"):TEXT("C failed to lock the camera"));
		if (Phase<=9 && !Test.Mark.Equals(Show->PerformerPose(),.001))
			return Fail(TEXT("Camera controls moved or turned the performer"));

		if (Phase==0) Test.Camera=View;
		if (Phase==0 || Phase==3)
		{
			Button(bPad?EKeys::Gamepad_LeftShoulder:EKeys::E,Phase==0);
			if (!bPad)
			{
				Button(EKeys::D,Phase==0);
				Axis(EKeys::MouseX,Phase==0?-22.f:0.f);
			}
		}
		if (bPad && Phase<=3)
		{
			Axis(EKeys::Gamepad_LeftX,Phase<3?-.8f:0.f);
			Axis(EKeys::Gamepad_RightX,Phase<3?.5f:0.f);
			Axis(EKeys::Gamepad_RightTriggerAxis,Phase<3?.4f:0.f);
		}
		if (Phase==5)
		{
			const FVector Travel=View.GetLocation()-Test.Camera.GetLocation();
			if (Travel.Z*(bPad?-1.:1.)<=.001 || Travel.Size2D()<.01 || View.Rotator().Equals(Test.Camera.Rotator(),.001))
				return Fail(bPad ? TEXT("Sticks and LB did not fly, aim and lower camera")
					: TEXT("D, mouse and E did not fly, aim and raise camera"));
			Test.Camera=View;
		}
		if (Phase==6 || Phase==8 || Phase==16 || Phase==18)
			Button(bPad?EKeys::Gamepad_LeftThumbstick:EKeys::C,Phase==6 || Phase==16);
		if (Phase>=6 && !View.Equals(Test.Camera,.001))
			return Fail(TEXT("Locking or walking the performer changed the camera shot"));
		if (bPad && Phase>=9 && Phase<=13)
		{
			Axis(EKeys::Gamepad_LeftY,Phase<13?-.8f:0.f);
			Axis(EKeys::Gamepad_RightX,Phase<13?.5f:0.f);
		}
		if (!bPad && (Phase==9 || Phase==13))
		{
			Button(EKeys::W,Phase==9);
			Button(EKeys::LeftShift,Phase==9);
			Axis(EKeys::MouseX,Phase==9?35.f:0.f);
		}
		if (Phase==15)
		{
			const FVector Walk=Test.Mark.InverseTransformPosition(Show->PerformerPose().GetLocation());
			if (Walk.X*(bPad?-1.:1.)<=.001 || Test.Mark.Rotator().Equals(Show->PerformerPose().Rotator(),.001))
				return Fail(bPad ? TEXT("Sticks did not walk and turn performer in locked shot")
					: TEXT("W and mouse did not walk and turn performer in locked shot"));
			Test.Mark=Show->PerformerPose();
		}
	}

	// Return to follow from both camera-control and performer-control states.
	if (Step>=109 && !Show->PerformerPose().Equals(Test.Mark,.001))
		return Fail(TEXT("Switching camera modes moved the performer"));
	if (Step==109 && (!bDetached || !bFlying)) return Fail(TEXT("Left stick click failed to release camera lock"));
	if (Step==109 || Step==111) Button(EKeys::F,Step==109);
	if (Step==113 && (bDetached || bFlying)) return Fail(TEXT("F did not restore follow from free camera"));
	if (Step==113 || Step==115) Button(EKeys::Gamepad_RightThumbstick,Step==113);
	if (Step==117 && (!bDetached || !bFlying)) return Fail(TEXT("Right stick click did not start in camera control"));
	if (Step==117 || Step==119) Button(EKeys::C,Step==117);
	if (Step==121)
	{
		if (!bDetached || bFlying) return Fail(TEXT("C did not restore the stationary shot"));
		Test.FollowTime=0.;
	}
	if (Step==121 || Step==123) Button(EKeys::Gamepad_RightThumbstick,Step==121);
	if (Step>=125)
	{
		if (bDetached || bFlying) return Fail(TEXT("Right stick click did not restore follow from camera lock"));
		// Use the same clamped time base as the follow blend, independent of render speed.
		Test.FollowTime+=FMath::Clamp(double(Player->GetWorld()->GetDeltaSeconds()),0.,.1);
		if (Test.FollowTime<.35) return true;
		const FVector Target=Test.Mark.GetLocation()+FVector(0,0,94);
		if (CameraDistance<299. || CameraDistance>391. || !View.Rotator().Equals((Target-View.GetLocation()).Rotation(),.01) ||
			FMath::Abs(FMath::FindDeltaAngleDegrees(View.Rotator().Yaw,Test.Mark.Rotator().Yaw))>.01)
			return Fail(TEXT("Follow camera did not return to the performer"));
		const double TakeEnd=Show->Position();
		Show->EndMovement();
		Show->Seek(Test.Start);
		if (!Show->PerformerPose().Equals(Test.Initial,.01))
			return Fail(TEXT("Camera movement altered the starting mark"));
		Show->Seek(TakeEnd);
		if (!Show->GetData().Validate() || !Show->PerformerPose().Equals(Test.Mark,.01))
			return Fail(TEXT("Free camera take did not replay the recorded performer pose"));
		Player->EndBlocking(false);
		if (Player->IsBlocking() || Player->IsBlockingFreeCamera() || Player->IsBlockingControllingCamera() ||
			Show->ControlledId().IsValid() || Show->RecordingMovement() ||
			Player->bShowMouseCursor!=Test.bCursor || Player->GetViewTarget()!=Test.View.Get() ||
			!Test.Editor.Equals(Player->GetPawn()->GetActorTransform(),.01)) return Fail(TEXT("Editor view restoration"));
		Show->Restore(MoveTemp(Test.Original));
		Show->Seek(Test.Start);
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_FREE_CAMERA_LOCK_PASS exclusive=1 keyboard=1 gamepad=1 resume=1 replay=1"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_FREE_CAMERA_PASS independent=1 keyboard=1 gamepad=1 follow=1 recording=1"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_BLOCKING_INPUT_PASS wasd=1 mouse=1 gamepad=1 record=1 discard=1 rewind=1 camera=1"));
		bFinished=true;
	}
	return true;
}
#endif
