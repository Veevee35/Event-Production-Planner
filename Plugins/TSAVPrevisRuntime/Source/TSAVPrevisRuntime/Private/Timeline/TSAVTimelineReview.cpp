// Copyright TSAV. All Rights Reserved.
#include "Timeline/TSAVTimeline.h"
#if !UE_BUILD_SHIPPING
#include "TSAVPrevisRuntime.h"
#include "Timeline/TSAVTimelineMidi.h"
#include "UI/TSAVTimelineWidget.h"
#include "Blocking/TSAVPerformer.h"
#include "Interaction/TSAVPlayerController.h"
#include "UI/TSAVSwitcherWidget.h"
#include "Lighting/TSAVLightingShow.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Scene/TSAVEventBuilder.h"
#include "TSAVDMXFixture.h"
#include "TSAVVideoSwitcher.h"
#include "Video/TSAVCameraActor.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

bool TSAVVerifyTimelineMedia(FString& Error);
bool TSAVCheckBlockingControls(ATSAVPlayerController* Player,int32 Step,FString& Error,bool& bFinished);

bool UTSAVTimeline::VerifyCameraMoves(FString& Error)
{
	auto Fail=[&](const TCHAR* Reason){Error=FString(Reason)+TEXT(" / ")+Note;return false;};
	if (!FApp::IsUnattended() || Armed(true) || Armed(false) || !Data.Cues.IsEmpty() ||
		!Data.Performers.IsEmpty() || !Data.CameraTracks.IsEmpty()) return Fail(TEXT("Expected an empty offline timeline"));
	TArray<ATSAVCameraActor*> Heads;
	for (TActorIterator<ATSAVCameraActor> It(GetWorld()); It; ++It)
	{
		if (It->bEnableViscaOverIp) return Fail(TEXT("External camera output enabled"));
		Heads.Add(*It);
	}
	if (Heads.Num()<2) return Fail(TEXT("Expected two cameras"));
	auto* A=Heads[0];
	auto* B=Heads[1];
	const auto Pose=[](ATSAVCameraActor* Camera,double Pan,double Tilt,double Focal,double Iris,double Focus){
		FTSAVCameraKey Key;
		Key.Pan=Pan; Key.Tilt=Tilt; Key.Focal=Focal; Key.Aperture=Iris; Key.Focus=Focus;
		Camera->ApplyCameraKey(Key);
	};
	const auto PanAt=[this](ATSAVCameraActor* Camera,double Time,double Pan){
		Seek(Time);
		return FMath::Abs(Camera->PanDegrees-Pan)<.01;
	};
	Seek(1.);
	Pose(A,0.,0.,24.,2.,1000.);
	if (!BeginCameraMove(A) || !Playing() || RecordingCameraId()!=A->CameraId || BeginCameraMove(B))
		return Fail(TEXT("Recording on an otherwise empty timeline"));
	Seek(12.);
	Next();
	if (Position()!=1.) return Fail(TEXT("Located during a camera take"));
	Pose(A,12.,6.,48.,6.,3000.);
	AdvanceTo(7.);
	Pause();
	if (Playing() || RecordingCamera() || !Data.Validate() || !PanAt(A,4.,6.) || A->TiltDegrees!=3.f ||
		A->FocalLengthMm!=36.f || A->Aperture!=4.f || A->FocusDistanceCm!=2000.f)
		return Fail(TEXT("Camera and lens interpolation"));
	Seek(3.);
	Pose(B,-12.,-4.,50.,4.,1200.);
	if (!BeginCameraMove(B) || ClearCameraMoves(A->CameraId) || ShiftCameraMoves(A->CameraId,2.))
		return Fail(TEXT("Camera track edit gates"));
	Pose(B,0.,0.,35.,2.8,1400.);
	AdvanceTo(9.);
	if (A->PanDegrees!=12.f || B->PanDegrees!=0.f) return Fail(TEXT("Other head playback while recording"));
	EndCameraMove();
	if (Data.CameraTracks.Num()!=2 || !Data.Validate() || !PanAt(A,6.,10.) || B->PanDegrees!=-6.f)
		return Fail(TEXT("Simultaneous camera tracks"));
	const auto Original=Data;
	Seek(4.);
	const FString OriginalCamera=A->CaptureTSAVState();
	A->SetPTZ(false);
	A->SetLensPreset(ETSAVLensPreset::Standard35);
	if (!BeginCameraMove(A)) return Fail(TEXT("Retake"));
	Pose(A,30.,0.,30.,2.,900.);
	if (A->LensPreset!=ETSAVLensPreset::Custom) return Fail(TEXT("Zoom away from prime lens"));
	AdvanceTo(4.5);
	EndCameraMove(false);
	if (Position()!=4. || A->PanDegrees!=6.f || A->LensPreset!=ETSAVLensPreset::Standard35 || A->FocalLengthMm!=35.f ||
		!FTSAVTimelineData::StaticStruct()->CompareScriptStruct(&Data,&Original,0))
		return Fail(TEXT("Discard failed to restore the original take, pose and lens"));
	if (!BeginCameraMove(A)) return Fail(TEXT("Short camera take"));
	Pose(A,30.,0.,50.,2.,900.);
	EndCameraMove();
	if (A->LensPreset!=ETSAVLensPreset::Standard35 || A->FocalLengthMm!=35.f ||
		!FTSAVTimelineData::StaticStruct()->CompareScriptStruct(&Data,&Original,0))
		return Fail(TEXT("A take shorter than one frame changed the lens or timeline"));
	if (!A->RestoreTSAVState(OriginalCamera)) return Fail(TEXT("Restore camera after prime lens check"));
	Seek(3.);
	if (!BeginCameraMove(A)) return Fail(TEXT("Punch in"));
	Pose(A,10.,0.,40.,3.,1100.);
	AdvanceTo(5.);
	EndCameraMove();
	if (!PanAt(A,2.,2.) || !PanAt(A,4.,7.) || !PanAt(A,6.,10.) || !Data.Validate())
		return Fail(TEXT("Camera punch boundaries"));
	if (!NameTake(A->CameraId,TEXT("Rehearsal")) || !SelectTake(A->CameraId,0) || !PanAt(A,4.,6.) ||
		!SelectTake(A->CameraId,0) || !PanAt(A,4.,7.) || Data.CameraTracks[0].ActiveTake!=TEXT("Rehearsal"))
		return Fail(TEXT("Review and restore camera takes"));
	if (!ClearCameraMoves(B->CameraId) || !ShiftCameraMoves(A->CameraId,70.) || Length()<76. ||
		ShiftCameraMoves(A->CameraId,86399.) || !PanAt(A,73.,7.)) return Fail(TEXT("Clear, retime and duration"));
	if (!SelectTake(B->CameraId,0) || !Data.Validate() || !Data.CameraTracks[1].Alternates.IsEmpty() ||
		!PanAt(B,6.,-6.) || !ClearCameraMoves(B->CameraId)) return Fail(TEXT("Restore cleared camera take"));
	Stop();
	Next();
	if (!Playing() || Position()!=70.) return Fail(TEXT("Next camera take"));
	Stop();
	auto Invalid=Original;
	Invalid.CameraTracks[0].Keys[1].Seconds=Invalid.CameraTracks[0].Keys[0].Seconds;
	if (Invalid.Validate()) return Fail(TEXT("Duplicate camera times accepted"));
	Invalid=Original;
	Invalid.CameraTracks[1].Id=Invalid.CameraTracks[0].Id;
	if (Invalid.Validate()) return Fail(TEXT("Duplicate camera IDs accepted"));
	Invalid=Original;
	Invalid.CameraTracks[0].Keys[0].Focal=-1.;
	if (Invalid.Validate()) return Fail(TEXT("Invalid lens accepted"));
	Restore(Original);
	Seek(2.);
	if (BeginCameraPair(A,A) || !BeginCameraPair(A,B)) return Fail(TEXT("Operator camera ownership"));
	Pose(A,24.,4.,35.,4.,1000.);
	Pose(B,-28.,7.,42.,3.,2200.);
	AdvanceTo(2.5);
	EndCameraMove();
	if (!Data.Validate() || !PanAt(A,2.5,24.) || B->PanDegrees!=-28.f) return Fail(TEXT("Paired camera recording"));
	const auto Both=Data;
	if (!BeginCameraPair(A,B)) return Fail(TEXT("Paired camera retake"));
	Pose(A,5.,0.,25.,4.,1200.);
	Pose(B,9.,0.,30.,4.,1300.);
	AdvanceTo(3.);
	EndCameraMove(false);
	if (!FTSAVTimelineData::StaticStruct()->CompareScriptStruct(&Data,&Both,0) || A->PanDegrees!=24.f || B->PanDegrees!=-28.f)
		return Fail(TEXT("Paired cancel should preserve both takes"));
	UE_LOG(LogTemp,Display,TEXT("TSAV_DUAL_CAMERA_PASS independent=1 cancel=1 ownership=1"));
	Restore(Original);
	return true;
}

bool UTSAVTimeline::VerifyBlocking(FString& Error)
{
	auto Fail=[&](const TCHAR* Reason){Error=FString(Reason)+TEXT(" / ")+Note;return false;};
	if (!FApp::IsUnattended() || !Data.Cues.IsEmpty() || !Data.Performers.IsEmpty()) return false;
	const auto Host=AddPerformer(), Guest=AddPerformer(), Speaker=AddPerformer();
	if (!Host.IsValid() || !Guest.IsValid() || !Speaker.IsValid() || RenamePerformer(Host,TEXT(" ")) ||
		!RenamePerformer(Host,TEXT("Host")) || !RenamePerformer(Guest,TEXT("Guest speaker")) ||
		!RenamePerformer(Speaker,TEXT("Moderator"))) return Fail(TEXT("Cast list"));
	const auto* First=FindPerformer(Host);
	const auto Mark=First->Home;
	const double Facing=First->Yaw;
	auto At=[&](FGuid Id,double Time)
	{
		Seek(Time);
		if (!ControlPerformer(Id)) return FVector(1.e8);
		const auto Position3D=PerformerPose().GetLocation();
		LeavePerformer();
		return Position3D;
	};
	Seek(1.);
	if (!ControlPerformer(Host) || ControlPerformer(Guest) || !BeginMovement() || !Playing() ||
		RemovePerformer(Host)) return Fail(TEXT("Single performer control"));
	MovePerformer(FVector(0,20,0),179.);
	AdvanceTo(2.);
	MovePerformer(FVector(0,20,0),-179.);
	AdvanceTo(3.);
	AdvanceTo(4.);
	AdvanceTo(5.);
	EndMovement();
	LeavePerformer();
	if (!At(Host,2.5).Equals(Mark+FVector(0,30,0),.05) || !ControlPerformer(Host) ||
		FMath::Abs(PerformerPose().Rotator().Yaw)<179.99 || First->Keys.Num()>5)
		return Fail(TEXT("Interpolated position and facing"));
	if (!BeginMovement()) return Fail(TEXT("Retake"));
	MovePerformer(FVector(0,7,0),Facing);
	AdvanceTo(2.75);
	EndMovement(false);
	if (Cursor!=2.5 || !PerformerPose().GetLocation().Equals(Mark+FVector(0,30,0),.05))
		return Fail(TEXT("Cancel restoration"));
	if (!BeginMovement()) return Fail(TEXT("Punch in"));
	MovePerformer(FVector(0,8,0),Facing);
	AdvanceTo(2.75);
	EndMovement();
	LeavePerformer();
	if (!At(Host,2).Equals(Mark+FVector(0,20,0),.05) || !At(Host,2.75).Equals(Mark+FVector(0,38,0),.05) ||
		!At(Host,4.).Equals(Mark+FVector(0,40,0),.05) || !ShiftMovement(Host,10.) ||
		!At(Host,11).Equals(Mark+FVector(0,20,0),.05)) return Fail(TEXT("Punch boundaries and retime"));
	if (!SelectTake(Host,0) || !At(Host,2.75).Equals(Mark+FVector(0,35,0),.05) || !SelectTake(Host,0) ||
		!At(Host,11).Equals(Mark+FVector(0,20,0),.05)) return Fail(TEXT("Compare walk-on passes"));
	const auto Temp=AddPerformer();
	if (!RemovePerformer(Temp) || FindPerformer(Temp) || !ClearMovement(Host) ||
		!At(Host,2).Equals(Mark,.05)) return Fail(TEXT("Remove and clear"));
	// Fill the active budget on another row, then try bringing back the
	// cleared take. A failed restore must leave both names and keys intact.
	{
		const auto Cleared=*FindPerformer(Host);
		auto& Busy=FindPerformer(Guest)->Keys;
		Busy.SetNum(1000000);
		for (int32 I=0; I<Busy.Num(); ++I) Busy[I].Seconds=I/30.;
		if (!Data.Validate() || SelectTake(Host,0) ||
			!FTSAVPerformerTrack::StaticStruct()->CompareScriptStruct(&Cleared,FindPerformer(Host),0))
			return Fail(TEXT("Capacity guard on cleared movement track"));
		Busy.Empty();
	}
	// Author the sample with the real recorder, including a second take on the host.
	auto Walk=[&](FGuid Id,double Start,double Duration,FVector Step)
	{
		Seek(Start);
		if (!ControlPerformer(Id) || !BeginMovement()) return false;
		for (int32 I=1; I<=32; ++I)
		{
			MovePerformer(Step,Facing);
			AdvanceTo(Start+Duration*I/32.);
		}
		EndMovement();
		LeavePerformer();
		return true;
	};
	if (!Walk(Host,1.,9.,FVector(-2,0,0)) || !Walk(Host,26.,8.,FVector(2,0,0)) ||
		!Walk(Guest,12.,14.,FVector(0,1,0)) || !Walk(Speaker,19.,12.,FVector(0,2,0)))
		return Fail(TEXT("Multi-character recording"));
	if (!Data.Validate() || !At(Host,18.).Equals(Mark+FVector(-64,0,0),.05) ||
		!At(Host,40.).Equals(Mark,.05)) return Fail(TEXT("Motion held between takes"));
	auto Invalid=Data;
	Invalid.Performers[0].Alternates[0].Keys[0].Seconds=-1;
	if (Invalid.Validate()) return Fail(TEXT("Invalid archived movement accepted"));
	Invalid=Data;
	Invalid.Performers[0].Keys[1].Seconds=Invalid.Performers[0].Keys[0].Seconds;
	if (Invalid.Validate()) return Fail(TEXT("Duplicate timestamps accepted"));
	Invalid=Data;
	Invalid.Performers[1].Id=Invalid.Performers[0].Id;
	if (Invalid.Validate()) return Fail(TEXT("Duplicate actor ID accepted"));
	Seek(0.);
	Play();
	AdvanceTo(16.);
	int32 Matches=0;
	for (TActorIterator<ATSAVPerformer> It(GetWorld()); It; ++It)
	{
		const auto Here=It->GetActorLocation();
		if (Here.Equals(Mark+FVector(-64,0,0),.1) ||
			Here.Equals(FindPerformer(Guest)->Home+FVector(0,32.*4./14.,0),.1) ||
			Here.Equals(FindPerformer(Speaker)->Home,.1)) ++Matches;
	}
	if (Matches!=3) return Fail(TEXT("Simultaneous playback"));
	Stop();
	return true;
}


namespace TSAVTimelineReview
{
	static bool Fail(const FString& Detail)
	{
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_TIMELINE_FAIL %s"),*Detail);
		FPlatformMisc::RequestExit(false);
		return false;
	}

	static bool Setup(UWorld* World)
	{
		auto* Timeline=World->GetSubsystem<UTSAVTimeline>();
		auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
		if (!Timeline || !Project) return Fail(TEXT("Timeline services unavailable"));
		FString Error;
		FTSAVEventOptions Options;
		Options.Guests=96;
		Options.bAdvanced=true;
		Options.bLighting=true;
		Options.bVideo=true;
		Options.Video.Cameras=3;
		Options.Rig.bPerimeter=true;
		Options.Rig.UplightCount=8;
		FTSAVEventLayout Layout;
		if (!FTSAVEventBuilder::Build(World,Options,Layout,Error)) return Fail(TEXT("Build venue / ")+Error);
		if (!FTSAVTimelineMidi::VerifyDecoder()) return Fail(TEXT("Offline MIDI parser"));
		if (!TSAVVerifyTimelineMedia(Error)) return Fail(TEXT("Media / ")+Error);

		auto* Show=ATSAVLightingShow::Find(World,true);
		auto* Router=UTSAVSwitcherWidget::FindRouter(World);
		if (!Show || !Router || Show->bNetworkOutput || Router->IsNDIProgramActive())
			return Fail(TEXT("Offline stage setup"));
		TArray<ATSAVDMXFixture*> Rig;
		for (TActorIterator<ATSAVDMXFixture> It(World); It; ++It) if (!It->IsShowAccessory()) Rig.Add(*It);
		if (Rig.IsEmpty()) return Fail(TEXT("No fixtures"));
		const TCHAR* Looks[]={TEXT("Doors open"),TEXT("Walk on"),TEXT("Keynote")};
		const FLinearColor Tints[]={FLinearColor(.02f,.16f,1.f),FLinearColor(.18f,.78f,1.f),FLinearColor(1.f,.78f,.52f)};
		const TCHAR* Shots[]={TEXT("Wide shot"),TEXT("Stage left"),TEXT("Lectern")};
		TArray<FGuid> Cameras;
		for (const auto& Source : Router->Inputs)
			if (Source.Kind==ETSAVVideoInputKind::CameraFeed) Cameras.Add(Source.InputId);
		if (Cameras.Num()<3) return Fail(TEXT("Missing camera inputs"));

		for (int32 I=0; I<3; ++I)
		{
			for (auto* Light : Rig)
				Light->ApplyNormalizedDMX(.5f,.56f,.08f+.08f*I,Tints[I],.5f);
			if (!Show->CaptureScene(I+1,Looks[I],I==1 ? .75f : 2.f))
				return Fail(TEXT("Capture lighting scene"));
		}
		if (!Timeline->GetCues().IsEmpty() || !Timeline->VerifyTimeline(Error) || !Timeline->GetCues().IsEmpty())
			return Fail(TEXT("Transport / ")+Error);

		Timeline->SetRate(25);
		if (!Timeline->VerifyCameraMoves(Error)) return Fail(TEXT("Camera moves / ")+Error);
		if (!Timeline->VerifyBlocking(Error)) return Fail(TEXT("Blocking / ")+Error);
		const auto Store=[Timeline](const FTSAVTimelineCue& Cue)
		{
			if (Timeline->SaveCue(Cue)) return true;
			return Fail(Cue.Name+TEXT(" / ")+Timeline->Status());
		};
		FTSAVTimelineCue Audio;
		Audio.Type=ETSAVCueType::Audio;
		Audio.Name=TEXT("Count-in");
		Audio.Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("TimelineQA/Count-in.wav"));
		Audio.Duration=1;
		Audio.Volume=.8f;
		if (!Store(Audio)) return false;

		const auto Scenes=Timeline->LightingChoices();
		const auto Sources=Timeline->VideoChoices();
		if (Scenes.Num()!=3 || Sources.Num()<3) return Fail(TEXT("Source menus"));
		const double Starts[]={0.,14.,36.};
		FGuid Keynote;
		for (int32 I=0; I<3; ++I)
		{
			auto Scene=Scenes[I];
			Scene.Seconds=Starts[I];
			Scene.Name=Looks[I];
			if (!Store(Scene)) return false;
			if (I==2) Keynote=Scene.Id;
			const auto* Source=Sources.FindByPredicate([&](const auto& Item){
				return Item.SwitcherId==Router->SwitcherId && Item.InputId==Cameras[I];});
			if (!Source) return Fail(TEXT("Missing switcher input"));
			auto Video=*Source;
			Video.Seconds=Starts[I]+2.;
			Video.Name=Shots[I];
			Video.Action=TEXT("Program");
			if (!Store(Video)) return false;
		}
		for (int32 I=0; I<2; ++I)
		{
			FTSAVTimelineCue Note;
			Note.Type=ETSAVCueType::Midi;
			Note.Name=I==0 ? TEXT("Opening graphic") : TEXT("Lower third");
			Note.Seconds=I==0 ? 6. : 43.;
			Note.Action=TEXT("Note");
			Note.Channel=2; Note.Data1=60+I; Note.Data2=110; Note.Gate=.25;
			if (!Store(Note)) return false;
		}

		// Exercise saved mappings without opening a physical device or sending any notes.
		auto Expected=Timeline->GetData();
		Expected.Input=TEXT("Show controller");
		Expected.Output=TEXT("Graphics control");
		auto& Binding=Expected.Bindings.AddDefaulted_GetRef();
		Binding.Action=TEXT("Cue"); Binding.Id=Keynote; Binding.Status=0x90; Binding.Key=48;
		if (!Expected.Validate()) return Fail(TEXT("Demo cue list"));
		Timeline->Restore(Expected);
		const auto Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("TimelineQA/Conference.tsav"));
		if (!Project->SaveProject(Path)) return Fail(TEXT("Save timeline project"));
		Timeline->Restore({});
		if (!Project->LoadProject(Path)) return Fail(TEXT("Reopen timeline project"));
		if (Timeline->Playing() || Timeline->Chase() || Timeline->Armed(true) || Timeline->Armed(false))
			return Fail(TEXT("Loading armed a device or started playback"));
		if (!FTSAVTimelineData::StaticStruct()->CompareScriptStruct(&Expected,&Timeline->GetData(),0))
			return Fail(TEXT("Timeline data changed on reload"));
		Timeline->Seek(4.);
		int32 Recalled=0;
		for (TActorIterator<ATSAVCameraActor> It(World); It; ++It)
		{
			if (It->CameraId==Expected.CameraTracks[0].Id && It->PanDegrees==6.f && It->FocalLengthMm==36.f) ++Recalled;
			if (It->CameraId==Expected.CameraTracks[1].Id && It->PanDegrees==-10.f) ++Recalled;
		}
		if (Recalled!=2) return Fail(TEXT("Saved camera moves did not reconnect to the restored heads"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CAMERA_MOVES_PASS cameras=2 lens=1 punch=1 cancel=1 scrub=1 reload=1"));
		const auto ReloadedScenes=Timeline->LightingChoices();
		const auto ReloadedSources=Timeline->VideoChoices();
		for (const auto& Cue : Timeline->GetCues())
		{
			if (Cue.Type==ETSAVCueType::Lighting && !ReloadedScenes.ContainsByPredicate([&](const auto& Item){
				return Item.StackId==Cue.StackId && Item.SceneId==Cue.SceneId;}))
				return Fail(TEXT("Scene link lost / ")+Cue.Name);
			if (Cue.Type==ETSAVCueType::Video && !ReloadedSources.ContainsByPredicate([&](const auto& Item){
				return Item.SwitcherId==Cue.SwitcherId && Item.InputId==Cue.InputId;}))
				return Fail(TEXT("Camera link lost / ")+Cue.Name);
		}
		Timeline->Seek(16.);
		return true;
	}

	static FDelayedAutoRegisterHelper Check(EDelayedRegisterRunPhase::EndOfEngineInit,[]{
		if (GIsEditor || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(),TEXT("TSAVTimelineQA"))) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Step=0,Tool=TWeakObjectPtr<UTSAVTimelineWidget>(),FullShow=FTSAVTimelineData()](float) mutable
		{
			auto* World=GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
			auto* Controller=World ? World->GetFirstPlayerController() : nullptr;
			if (!World || !World->HasBegunPlay() || !Controller || !Controller->GetLocalPlayer()) return true;
			if (FScreenshotRequest::IsScreenshotRequested()) return true;
			if (Step==0 || Step==18)
			{
				auto* Timeline=World->GetSubsystem<UTSAVTimeline>();
				if (!Timeline) return Fail(TEXT("Missing timeline for review"));
				if (Step==0)
				{
					if (!Setup(World)) return false;
					// Give each group the first visible motion lane in its screenshot.
					FullShow=Timeline->GetData();
					auto Moves=FullShow;
					Moves.Performers.Reset();
					Timeline->Restore(MoveTemp(Moves));
					Timeline->Seek(4.);
				}
				else
				{
					if (Tool.IsValid()) Tool->RemoveFromParent();
					Timeline->Restore(MoveTemp(FullShow));
					Timeline->Seek(16.);
				}
				Tool=CreateWidget<UTSAVTimelineWidget>(Controller);
				if (!Tool.IsValid()) return Fail(TEXT("Create timeline widget"));
				Tool->AddToViewport(400);
			}
			if (Step==14)
				FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("CameraMoves.png")),true,false);
			if (Step==32)
				FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Timeline.png")),true,false);
			if (Step==40 && Tool.IsValid()) Tool->RemoveFromParent();
			const int32 InputStep=Step-41;
			++Step;
			if (InputStep<0) return true;
			FString Error;
			bool bFinished=false;
			if (!TSAVCheckBlockingControls(Cast<ATSAVPlayerController>(Controller),InputStep,Error,bFinished))
				return Fail(TEXT("Blocking input / ")+Error);
			if (InputStep==35 || InputStep==76 || InputStep==86)
			{
				const TCHAR* File=InputStep==35 ? TEXT("Blocking.png") :
					InputStep==76 ? TEXT("FreeCamera.png") : TEXT("FreeCameraLocked.png");
				FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),true,false);
			}
			if (!bFinished) return true;
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_BLOCKING_PASS cast=3 punch=1 cancel=1 keyboard=1 controller=1 restore=1"));
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_TIMELINE_PASS media=1 midi=1 lighting=3 cameras=3 cues=9 project=1 disarmed=1"));
			FPlatformMisc::RequestExit(false);
			return false;
		}));
	});
}
#endif
