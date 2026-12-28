// Copyright TSAV. All Rights Reserved.
#include "Timeline/TSAVTimeline.h"
#include "TSAVOutputPolicy.h"
#include "Timeline/TSAVTimelineAudio.h"
#include "Timeline/TSAVTimelineMidi.h"
#include "EngineUtils.h"
#include "Lighting/TSAVLightingShow.h"
#include "TSAVVideoSwitcher.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Project/TSAVOpening66.h"
#if !UE_BUILD_SHIPPING
#include "Blocking/TSAVPerformer.h"
#endif

namespace TSAVTransport
{
	static ATSAVVideoSwitcher* Router(UWorld* World,FGuid Id)
	{
		for (TActorIterator<ATSAVVideoSwitcher> It(World); It; ++It) if (It->SwitcherId==Id) return *It;
		return nullptr;
	}

	static bool IsTake(const FTSAVTimelineCue& Cue)
	{
		return Cue.Action==TEXT("Cut") || Cue.Action==TEXT("Auto");
	}

	static FString MessageName(uint8 Status,int32 Key)
	{
		const int32 Kind=Status&0xf0;
		return FString::Printf(TEXT("Ch %d  %s %d"),(Status&15)+1,Kind==0x90?TEXT("Note"):Kind==0xb0?TEXT("CC"):TEXT("PC"),Key);
	}
}

struct UTSAVTimeline::FRun
{
	struct FObservation
	{
		ETSAVCueType Lane;
		FString Label, Scheduled, Dispatched, Problem;
		double DelayMs, FrameMs;
	};
	TArray<FObservation> Observations;
	FString Origin;
	int32 Expected=0;
	FTSAVTimelineMidi Midi;
	TMap<FGuid,TSharedPtr<FTSAVTimelineAudio>> Clips;
	TSet<FGuid> Active, Failed;
	TMap<int32,double> NoteEnds;
	TSet<int32> HighControllers;
	FTSAVTimelineBinding Learning;
	int32 NextIndex=0, NextFixed=0, Conflicts=0;
	double HeldAt=0., Shift=0., ReleasedAt=-1., FixedThrough=0.;
	TSet<FGuid> FixedSent;
	double LastTick=0, LastPacket=0, LastCode=-1;
	bool bFullLocate=false;
#if !UE_BUILD_SHIPPING
	bool bSimulate=false;
	TArray<FTSAVMidiMessage> Sent;
#endif
	bool Send(uint8 Status,uint8 Key,uint8 Value,FString& Error)
	{
#if !UE_BUILD_SHIPPING
		if (bSimulate) { Sent.Add({Status,Key,Value,-1}); return true; }
#endif
		return Midi.Send(Status,Key,Value,Error);
	}
};

void UTSAVTimeline::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Run=MakeShared<FRun>();
	ResetBlocking();
	Note=TEXT("Add a cue at the playhead. MIDI ports start disarmed.");
}

void UTSAVTimeline::Deinitialize()
{
	CameraRecording.Reset();
	CastState.Reset();
	Run.Reset();
	Super::Deinitialize();
}

TStatId UTSAVTimeline::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTSAVTimeline,STATGROUP_Tickables);
}

void UTSAVTimeline::Restore(FTSAVTimelineData NextData)
{
	TSAVOpening66::Relink(NextData);
	CameraRecording.Reset();
	Data.CameraTracks.Reset();
	ResetBlocking();
	Data.Performers.Reset();
	Data.Props.Reset();
	Stop();
	Run=MakeShared<FRun>();
	Data=MoveTemp(NextData);
	Data.Cues.StableSort([](const auto& A,const auto& B){return A.Seconds<B.Seconds;});
	EvaluateBlocking(true);
	EvaluateCameraMoves();
	Note=TEXT("Ready. Arm MIDI ports for this session.");
	++Generation;
}

void UTSAVTimeline::ReleaseNotes()
{
	Run->Midi.ReleaseNotes();
	Run->NoteEnds.Reset();
}

void UTSAVTimeline::Release(bool bStop)
{
	ReleaseNotes();
	Run->Clips.Reset();
	Run->Active.Reset();
	Run->Failed.Reset();
	if (bStop)
		if (auto* Show=ATSAVLightingShow::Find(GetWorld())) Show->TimelineRelease();
	bPlaying=false;
}

void UTSAVTimeline::Stop()
{
	if (RecordingCamera()) EndCameraMove();
	if (RecordingMovement()) EndMovement();
	Release(true);
	Run->HeldAt=0.;
	Cursor=0.;
	bLocated=true;
	bChase=false;
	Run->LastCode=-1.;
	EvaluateBlocking(true);
	EvaluateCameraMoves();
	Note=TEXT("Stopped");
}

void UTSAVTimeline::Pause()
{
	if(Holding())
	{
		Run->Shift+=FMath::Max(0.,FPlatformTime::Seconds()-Run->HeldAt);
		FixedCues(Cursor+Run->Shift);
		Run->HeldAt=0.;
	}
	if (RecordingCamera()) { EndCameraMove(); return; }
	if (RecordingMovement()) { EndMovement(); return; }
	Release(false);
	bChase=false;
	Note=TEXT("Paused");
}

void UTSAVTimeline::Seek(double Seconds)
{
	if (!FMath::IsFinite(Seconds) || RecordingMovement() || RecordingCamera()) return;
	const bool Resume=bPlaying;
	Run->HeldAt=0.;
	Release(true);
	bChase=false;
	bLocated=true;
	Cursor=FMath::Clamp(Seconds,0.,86399.999);
	EvaluateBlocking(true);
	EvaluateCameraMoves();
	if (Resume) StartAt(Cursor,true);
	else Note=TEXT("Located. Press Play to recall audio and scene positions.");
}

void UTSAVTimeline::Next()
{
	if(Holding()){ResumeHold();return;}
	if (ControlledId().IsValid() || RecordingCamera()) return;
	double Earliest=86400.;
	for (const auto& C : Data.Cues)
		if (C.Seconds>Cursor+1.e-6 || (!bPlaying && bLocated && C.Seconds==Cursor))
		{
			Earliest=C.Seconds;
			break;
		}
	const auto FindTake=[&](const auto& Tracks){
		for (const auto& Row : Tracks)
			for (const auto& K : Row.Keys)
			{
				if (K.Seconds>=Earliest) break;
				if (K.bCut && (K.Seconds>Cursor+1.e-6 || (!bPlaying && bLocated && K.Seconds==Cursor)))
				{ Earliest=K.Seconds; break; }
			}
	};
	FindTake(Data.Performers);
	FindTake(Data.CameraTracks);
	if (Earliest<86400.) { bChase=false; StartAt(Earliest,true); return; }
	Note=TEXT("No later cues.");
}

void UTSAVTimeline::Play()
{
	if(Holding()){ResumeHold();return;}
	if (bPlaying) return;
	bChase=false;
	StartAt(Cursor,bLocated);
}

void UTSAVTimeline::StartAt(double Seconds,bool bLocate)
{
	if (ControlledId().IsValid() && !RecordingMovement()) return;
	if (Data.Cues.IsEmpty() && Data.Performers.IsEmpty() && Data.CameraTracks.IsEmpty() && !RecordingCamera())
	{Note=TEXT("Add a cue or record a take to play this timeline."); return;}
	if (bLocate) Release(true);
	Cursor=Seconds;
	bPlaying=true;
	Note=bChase?TEXT("Following MIDI timecode"):TEXT("Playing");
	if (bLocate)
	{
		Run->NextIndex=0;
		Run->HeldAt=Run->Shift=0.;
		Run->ReleasedAt=-1.;
		Run->NextFixed=Run->Conflicts=0;
		Run->FixedSent.Reset();
		while (Data.Cues.IsValidIndex(Run->NextIndex) && Data.Cues[Run->NextIndex].Seconds<Cursor-1.e-6) ++Run->NextIndex;
		Run->Observations.Reset();
		Run->Origin=Format(Seconds)+(bChase?TEXT(" / MIDI timecode"):TEXT(" / internal transport"));
		Run->Expected=Data.Cues.Num()-Run->NextIndex;
		if (Run->NextIndex) LocateTargets(Cursor);
	}
	bLocated=false;
	QueueAudio();
	ResumeAudio();
	AdvanceTo(Cursor);
	Run->LastTick=FPlatformTime::Seconds();
}

// Scrubbing must not replay one-shot external messages or toggle a switcher for
// every cut crossed. Recall only the last absolute route and scene per target.
void UTSAVTimeline::LocateTargets(double Seconds)
{
	TMap<FGuid,int32> Scenes;
	TMap<TPair<FGuid,FString>,int32> Routes;
	for (int32 I=0; I<Run->NextIndex; ++I)
	{
		const auto& C=Data.Cues[I];
		if (C.Type==ETSAVCueType::Lighting) Scenes.Add(C.StackId,I);
		else if (C.Type==ETSAVCueType::Video)
		{
			if (TSAVTransport::IsTake(C))
			{
				const auto P=MakeTuple(C.SwitcherId,FString(TEXT("Program")));
				const auto V=MakeTuple(C.SwitcherId,FString(TEXT("Preview")));
				const int32* Preview=Routes.Find(V);
				if (!Preview) continue;
				const int32 Taken=*Preview;
				if (const int32* Prior=Routes.Find(P)) Routes.Add(V,*Prior);
				else Routes.Remove(V);
				Routes.Add(P,Taken);
			}
			else Routes.Add({C.SwitcherId,C.Action},I);
		}
	}
	TArray<int32> Order;
	Scenes.GenerateValueArray(Order);
	Order.Sort();
	for (int32 I : Order) Trigger(Data.Cues[I],Seconds-Data.Cues[I].Seconds);
	for (const auto& Entry : Routes)
	{
		auto Route=Data.Cues[Entry.Value];
		Route.Action=Entry.Key.Value;
		Trigger(Route,0);
	}
}

void UTSAVTimeline::QueueAudio()
{
	// Open upcoming readers before their downbeat. XAudio queues a bounded
	// window of PCM per clip, irrespective of the duration of the source file.
	for (int32 I=Run->NextIndex; I<Data.Cues.Num() && Data.Cues[I].Seconds<=Cursor+2.; ++I)
	{
		const auto& C=Data.Cues[I];
		if (C.Type!=ETSAVCueType::Audio || Run->Clips.Contains(C.Id) || Run->Failed.Contains(C.Id)) continue;
		if (Run->Clips.Num()>=32) break;
		auto Clip=MakeShared<FTSAVTimelineAudio>();
		FString Problem;
		if (Clip->Open(C.Path,Problem)) Run->Clips.Add(C.Id,Clip);
		else {Run->Failed.Add(C.Id); Note=C.Name+TEXT(" / ")+Problem;}
	}
}

void UTSAVTimeline::ResumeAudio()
{
	for (int32 I=0; I<FMath::Max(Run->NextIndex,Run->NextFixed); ++I)
	{
		const auto& C=Data.Cues[I];
		if (I>=Run->NextIndex && !Run->FixedSent.Contains(C.Id))continue;
		const double Time=Cursor+(C.bFixedTime?Run->Shift:0.);
		if (C.Type==ETSAVCueType::Audio && !Run->Active.Contains(C.Id) && Time<C.Seconds+C.Duration) Trigger(C,Time-C.Seconds);
	}
}

bool UTSAVTimeline::Trigger(const FTSAVTimelineCue& C,double Late)
{
	switch (C.Type)
	{
	case ETSAVCueType::Audio:
	{
		if (Late>=C.Duration) { Note=TEXT("Audio window missed."); return false; }
		if (Run->Failed.Contains(C.Id)) { Note=TEXT("Could not pre-load audio. Check the linked file."); return false; }
		if (Run->Active.Num()>=32) {Note=TEXT("Already playing 32 audio clips.");return false;}
		auto& Clip=Run->Clips.FindOrAdd(C.Id);
		FString Problem;
		bool Ready=Clip.IsValid();
		if (!Ready) {Clip=MakeShared<FTSAVTimelineAudio>(); Ready=Clip->Open(C.Path,Problem);}
		if (Ready && Clip->Play(Late,C.Volume,Problem)) Run->Active.Add(C.Id);
		else
		{
			Note=C.Name+TEXT(" / ")+Problem;
			Run->Failed.Add(C.Id);
			Run->Clips.Remove(C.Id);
			return false;
		}
		break;
	}
	case ETSAVCueType::Lighting:
	{
		auto* Show=ATSAVLightingShow::Find(GetWorld());
		if (Show && Show->IsBlind()) { Note=TEXT("Blind is holding lighting. Timeline lighting cue skipped."); return false; }
		if (!Show || !Show->TimelineGo(C.StackId,C.SceneId,float(Late),C.bFixedTime)) { Note=TEXT("Missing lighting scene / ")+C.Name; return false; }
		break;
	}
	case ETSAVCueType::Video:
	{
		auto* Desk=TSAVTransport::Router(GetWorld(),C.SwitcherId);
		if (!Desk) { Note=TEXT("Missing switcher / ")+C.Name; return false; }
		if (TSAVTransport::IsTake(C))
		{
			if (!Desk->GetBusInputId(TEXT("Preview")).IsValid()) { Note=TEXT("Choose a Preview input before a take."); return false; }
			else if (C.Action==TEXT("Auto")) Desk->AutoTransition();
			else Desk->Cut();
		}
		else if (!Desk->SetBusInput(FName(*C.Action),C.InputId)) { Note=TEXT("Missing switcher input / ")+C.Name; return false; }
		break;
	}
	case ETSAVCueType::Midi: return DispatchMidi(C);
	}
	return true;
}

FString UTSAVTimeline::SyncReport() const
{
	auto Html=[](FString S)
	{
		return S.Replace(TEXT("&"),TEXT("&amp;")).Replace(TEXT("<"),TEXT("&lt;")).Replace(TEXT(">"),TEXT("&gt;"));
	};
	FString Out=TEXT("<!doctype html><html lang=en><meta charset=utf-8><title>Rehearsal sync report</title>")
		TEXT("<style>body{margin:4%;font:15px system-ui;color:#172c42}table{border-collapse:collapse;width:100%;margin:1em 0 2em;font-variant-numeric:tabular-nums}")
		TEXT("th,td{padding:.55em;text-align:left;border-bottom:1px solid #ccd8df;overflow-wrap:anywhere}th{background:#eaf2fc}tr{break-inside:avoid}b{color:#a34000}h1{margin-bottom:.2em}</style>")
		TEXT("<body><header>EVENT PRODUCTION PLANNER &nbsp; / &nbsp; TIMELINE</header><h1>Rehearsal sync report</h1>");
	Out+=FString::Printf(TEXT("%s &nbsp; / &nbsp; Start %s &nbsp; / &nbsp; %d of %d scheduled cues attempted"),
		*FDateTime::Now().ToString(),*Run->Origin,Run->Observations.Num(),Run->Expected);
	if(Run->Shift>0.)Out+=FString::Printf(TEXT("<p>Manual holds added %.2f seconds to flexible cues. %d fixed-time conflicts. Dispatch includes the hold, offsets exclude intentional waits.</p>"),Run->Shift,Run->Conflicts);
	Out+=TEXT("<p>Offsets measure local dispatch completion against the playback clock, including same-frame processing. ")
		TEXT("Late means at least one timeline frame. Audio can catch up by seeking. These measurements exclude downstream device latency, manual triggers and locate recalls.</p>")
		TEXT("<table><thead><tr><th>Lane<th>Sent<th>Late<th>Skipped<th>Mean delay<th>Worst delay</thead><tbody>");
	const TCHAR* Lanes[]={TEXT("Audio"),TEXT("Lighting"),TEXT("Video"),TEXT("MIDI")};
	for (int32 I=0; I<4; ++I)
	{
		int32 Count=0, Late=0, Failed=0;
		double Sum=0., Peak=0.;
		for (const auto& Row:Run->Observations)
		{
			if (int32(Row.Lane)!=I) continue;
			if (!Row.Problem.IsEmpty()) { ++Failed; continue; }
			++Count;
			if (Row.DelayMs>=Row.FrameMs) ++Late;
			Sum+=Row.DelayMs;
			Peak=FMath::Max(Peak,Row.DelayMs);
		}
		Out+=FString::Printf(TEXT("<tr><th>%s<td>%d<td>%d<td>%d"),Lanes[I],Count,Late,Failed);
		Out+=Count?FString::Printf(TEXT("<td>%.2f ms<td>%.2f ms"),Sum/Count,Peak):FString(TEXT("<td>-<td>-"));
	}
	Out+=TEXT("</tbody></table><h2>Cue log</h2><table><thead><tr><th>Lane<th>Cue<th>Scheduled<th>Dispatch<th>Offset<th>Frames<th>Result</thead><tbody>");
	for (const auto& Row:Run->Observations)
	{
		Out+=FString::Printf(TEXT("<tr><td>%s<td>%s<td>%s"),Lanes[int32(Row.Lane)],*Html(Row.Label),*Row.Scheduled);
		if (!Row.Problem.IsEmpty()) Out+=TEXT("<td>-<td>-<td>-<td><b>Skipped</b> &middot; ")+Html(Row.Problem);
		else Out+=FString::Printf(TEXT("<td>%s<td>%+.2f ms<td>%+.2f<td>%s"),*Row.Dispatched,Row.DelayMs,Row.DelayMs/Row.FrameMs,
			Row.DelayMs>=Row.FrameMs?TEXT("<b>Late</b>"):TEXT("On time"));
	}
	return Out+TEXT("</tbody></table></body></html>");
}

void UTSAVTimeline::ExportSyncReport()
{
	if (bPlaying) { Note=TEXT("Pause or stop before exporting the sync report."); return; }
	if (Run->Observations.IsEmpty()) { Note=TEXT("Play scheduled cues, then pause or stop to export a sync report."); return; }
	const FString Dir=UTSAVProjectSubsystem::GetProjectsDirectory()/TEXT("Exports");
	const FString File=FPaths::ConvertRelativePathToFull(Dir/(TEXT("Rehearsal-")+FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S-"))+
		FGuid::NewGuid().ToString().Left(8)+TEXT(".html")));
	if (!IFileManager::Get().MakeDirectory(*Dir,true) ||
		!FFileHelper::SaveStringToFile(SyncReport(),*File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{ Note=TEXT("Could not write sync report to the project Exports folder."); return; }
	Note=TEXT("Saved to ")+File;
	if (!FApp::IsUnattended()) FPlatformProcess::LaunchFileInDefaultExternalApplication(*File);
}

void UTSAVTimeline::Fire(FGuid Id)
{
	if (RecordingCamera()) return;
	if (const auto* C=FindCue(Id))
	{
		if (C->Type==ETSAVCueType::Audio) { bChase=false; StartAt(C->Seconds,true); }
		else
		{
			Trigger(*C,0);
			if (!bPlaying && C->Type==ETSAVCueType::Lighting)
				if (auto* Show=ATSAVLightingShow::Find(GetWorld())) Show->TimelineAdvance(float(C->Duration));
		}
	}
}

bool UTSAVTimeline::Holding() const
{
	return Run && Run->HeldAt>0.;
}

void UTSAVTimeline::ScheduledCue(const FTSAVTimelineCue& C,double Seconds,double FrameStart)
{
	// Use the transport target, not Cursor (which has just been snapped to the cue).
		// Include time spent processing earlier events and submitting this event.
		const bool Sent=Trigger(C,C.Type==ETSAVCueType::Audio ? FMath::Max(0.,Seconds-C.Seconds) : 0.);
		const double At=Seconds+(FPlatformTime::Seconds()-FrameStart);
		const double Fps=Rate()==2997?30000./1001.:double(Rate());
		Run->Observations.Add(FRun::FObservation{C.Type,C.Name+(C.Action.IsEmpty()?FString():TEXT(" / ")+C.Action),
			Format(C.Seconds),Format(At+(C.bFixedTime?0.:Run->Shift)),Sent?FString():Note.IsEmpty()?FString(TEXT("Dispatch failed")):Note,
			1000.*(At-C.Seconds),1000./Fps});
}

void UTSAVTimeline::FixedCues(double Through)
{
	if (bChase || !Holding())return;
	const double Start=FPlatformTime::Seconds();
	auto* Show=ATSAVLightingShow::Find(GetWorld());
	auto AdvanceFixed=[&](double To)
	{
		if (Show && To>Run->FixedThrough) Show->TimelineAdvance(float(To-Run->FixedThrough),true);
		Run->FixedThrough=FMath::Max(Run->FixedThrough,To);
	};
	Run->NextFixed=FMath::Max(Run->NextFixed,Run->NextIndex);
	while(Data.Cues.IsValidIndex(Run->NextFixed) && Data.Cues[Run->NextFixed].Seconds<=Through+1.e-6)
	{
		const auto& C=Data.Cues[Run->NextFixed++];
		if (C.bFixedTime && !Run->FixedSent.Contains(C.Id))
		{
			AdvanceFixed(C.Seconds);
			ScheduledCue(C,Through,Start);
			Run->FixedSent.Add(C.Id);
			if (Holding())Note=TEXT("HOLD / Fixed cue reached: ")+C.Name+TEXT(". Press Go to continue.");
		}
	}
	AdvanceFixed(Through);
}

void UTSAVTimeline::ResumeHold()
{
	if(!Holding())return;
	const double Waited=FMath::Max(0.,FPlatformTime::Seconds()-Run->HeldAt);
	Run->Shift+=Waited;
	FixedCues(Cursor+Run->Shift);
	Run->HeldAt=0.;
	Run->ReleasedAt=Cursor;
	Run->LastTick=FPlatformTime::Seconds();
	bPlaying=true;
	ResumeAudio();
	int32 Conflicts=0;
	double End=0.;
	for(int32 I=Run->NextIndex;I<Data.Cues.Num();++I)
	{
		const auto& C=Data.Cues[I];
		if (C.bFixedTime)
		{
			if(C.Seconds<End+1.e-6)++Conflicts;
		}
		else End=FMath::Max(End,C.Seconds+Run->Shift+FMath::Max(0.,C.Duration));
	}
	Run->Conflicts=Conflicts;
	Note=FString::Printf(TEXT("Go / flexible cues delayed %.2f s. %d fixed-time conflicts."),Run->Shift,Conflicts);
	AdvanceTo(Cursor);
}

void UTSAVTimeline::AdvanceTo(double Seconds)
{
	const double FrameStart=FPlatformTime::Seconds();
	auto* Show=ATSAVLightingShow::Find(GetWorld());
	auto AdvanceLights=[&](double To){
		if (Show && To>Cursor) Show->TimelineAdvance(float(To-Cursor));
		Cursor=To;
	};
	// Split a long frame at every event boundary. A cue at zero or at a
	// resume point must fire once, even when multiple lanes share that time.
	while (Data.Cues.IsValidIndex(Run->NextIndex))
	{
		const auto& C=Data.Cues[Run->NextIndex];
		if (C.bFixedTime && Run->FixedSent.Contains(C.Id)) { ++Run->NextIndex; continue; }
		// After a hold, interleave by effective show time. A fixed cue
		// later in the list can now precede a deferred flexible cue.
		if (!bChase && Run->Shift>0.)
		{
			Run->NextFixed=FMath::Max(Run->NextFixed,Run->NextIndex);
			while (Data.Cues.IsValidIndex(Run->NextFixed) && !Data.Cues[Run->NextFixed].bFixedTime) ++Run->NextFixed;
			if (Data.Cues.IsValidIndex(Run->NextFixed))
			{
				const auto& Fixed=Data.Cues[Run->NextFixed];
				const double Due=Fixed.Seconds-Run->Shift;
				if (Due<=Seconds+1.e-6 && Due<=C.Seconds)
				{
					AdvanceLights(FMath::Max(Cursor,Due));
					ScheduledCue(Fixed,Seconds+Run->Shift,FrameStart);
					Run->FixedSent.Add(Fixed.Id);
					++Run->NextFixed;
					continue;
				}
			}
		}
		if(C.Seconds>Seconds+1.e-6) break;
		++Run->NextIndex;
		AdvanceLights(FMath::Max(Cursor,C.Seconds));
		if (C.bHoldBefore && !bChase && !RecordingCamera() && !RecordingMovement() && Run->ReleasedAt!=C.Seconds)
		{
			--Run->NextIndex;
			Run->HeldAt=FPlatformTime::Seconds()-FMath::Max(0.,Seconds-Cursor);
			Run->FixedThrough=Cursor+Run->Shift;
			Run->ReleasedAt=-1;
			for(auto It=Run->Active.CreateIterator();It;++It)
			{
				const auto* Cue=FindCue(*It);
				if(Cue && Cue->bFixedTime)continue;
				Run->Clips.Remove(*It);
				It.RemoveCurrent();
			}
			Note=TEXT("HOLD / ")+C.Name+TEXT("   Fixed cues remain live. Press Go to continue.");
			EvaluateBlocking(); EvaluateCameraMoves();
			FixedCues(Seconds+Run->Shift);
			return;
		}
		ScheduledCue(C,Seconds,FrameStart);
	}
	AdvanceLights(Seconds);
	EvaluateBlocking();
	EvaluateCameraMoves();
	if (RecordingCamera() && !CaptureCameraMove(false))
	{
		EndCameraMove(false);
		Note=TEXT("Camera or recording capacity unavailable. Previous take preserved.");
	}
	if (RecordingMovement()) CaptureMovement(false);
}

void UTSAVTimeline::Tick(float DeltaSeconds)
{
	if (!Run) return;
	const double Now=FPlatformTime::Seconds();
	if (Armed(true) || Armed(false))
	{
		const bool In=Armed(true), Out=Armed(false);
		TArray<FTSAVMidiMessage> Messages;
		Run->Midi.Drain(Messages);
		if (In!=Armed(true) || Out!=Armed(false))
		{
			if (!Armed(true)) {if (bChase) Pause(); Run->Learning={}; Run->HighControllers.Reset();}
			if (!Armed(false)) Run->NoteEnds.Reset();
			Note=Run->Midi.LastError();
			++Generation;
		}
		if (Armed(true)) for (const auto& M : Messages) ProcessMidi(M,Now);
	}
	for (auto It=Run->NoteEnds.CreateIterator(); It; ++It)
	{
		if (Now<It.Value()) continue;
		FString Error;
		if (!Run->Send(0x80|(It.Key()>>7),It.Key()&127,0,Error)) Note=Error;
		It.RemoveCurrent();
	}
	if (!bPlaying) return;
	if (bChase && Now-Run->LastPacket>.35)
	{
		Pause();
		bChase=true;
		Run->LastCode=-1;
		Note=TEXT("MIDI timecode lost. Holding until it returns.");
		return;
	}
	double Target=Cursor+FMath::Max(0.,Now-Run->LastTick);
	Run->LastTick=Now;
	if (bChase && Run->LastCode>=0.) Target=FMath::Max(Cursor,Run->LastCode+FMath::Max(0.,Now-Run->LastPacket));
	bool bClockFound=false;
	for (auto It=Run->Active.CreateIterator(); It; ++It)
	{
		auto& Clip=*Run->Clips.FindChecked(*It);
		Clip.Tick();
		const double Time=Clip.Position();
		const auto* C=FindCue(*It);
		if (Time<0 || !C || Time>=C->Duration)
		{
			if (C && Cursor<C->Seconds+C->Duration-.2) Note=TEXT("Audio ended early / ")+C->Name;
			Run->Clips.Remove(*It);
			It.RemoveCurrent();
			continue;
		}
		if (bChase)
		{
			// The audio device and external timecode can have different clock drift.
			// Leave small quarter-frame fluctuations alone to avoid audible restarts.
			const double Offset=Target-C->Seconds;
			if (Offset>=0. && Offset<C->Duration && FMath::Abs(Offset-Time)>.12)
			{
				FString Error;
				if (!Clip.Play(Offset,C->Volume,Error)) Note=C->Name+TEXT(" / ")+Error;
			}
		}
		else if (!bClockFound && !C->bFixedTime)
		{
			// Use samples consumed by the output voice instead of accumulating game time.
			Target=FMath::Max(Cursor,C->Seconds+Time);
			bClockFound=true;
		}
	}
	if (Holding())
	{
		FixedCues(Cursor+Run->Shift+FMath::Max(0.,Now-Run->HeldAt));
		return;
	}
	AdvanceTo(FMath::Min(86400.,Target));
	if (!bPlaying) return;
	QueueAudio();
	if (Cursor>=86400. || (!bChase && !RecordingMovement() && !RecordingCamera() && Run->NextIndex>=Data.Cues.Num() && Run->Active.IsEmpty() &&
		Run->NoteEnds.IsEmpty() && Cursor>=Length())) {Stop();Note=TEXT("End of timeline");}
}

TArray<FString> UTSAVTimeline::MidiPorts(bool bInput) const
{
	return bInput?FTSAVTimelineMidi::Inputs():FTSAVTimelineMidi::Outputs();
}

void UTSAVTimeline::SelectPort(bool bInput,const FString& Name)
{
	FString& Value=bInput?Data.Input:Data.Output;
	if (Value==Name) return;
	Arm(bInput,false);
	Value=Name;
	Changed();
}

bool UTSAVTimeline::Armed(bool bInput) const
{
#if !UE_BUILD_SHIPPING
	if (Run && Run->bSimulate) return true;
#endif
	return Run && (bInput?Run->Midi.IsInputOpen():Run->Midi.IsOutputOpen());
}

void UTSAVTimeline::Arm(bool bInput,bool bEnable)
{
	if (!bInput && bEnable && UTSAVOutputPolicy::Blocked(this,ETSAVOutput::Midi)) {Note=TEXT("Private rehearsal locks MIDI out. Review Outputs first."); return;}
	if (bEnable==Armed(bInput)) return;
	if (!bEnable)
	{
		if (bInput)
		{
			if (bChase) Pause();
			Run->Learning={};
			Run->HighControllers.Reset();
			Run->Midi.CloseInput();
		}
		else { ReleaseNotes(); Run->Midi.CloseOutput(); }
		Note=bInput?TEXT("MIDI input disarmed."):TEXT("MIDI output disarmed.");
	}
	else
	{
		if (FApp::IsUnattended()) { Note=TEXT("MIDI is disabled in unattended mode."); return; }
		if (Port(bInput).IsEmpty()) { Note=TEXT("Choose a MIDI port first."); return; }
		// The same virtual bus in both directions can retrigger its own cues.
		if (Armed(!bInput) && Data.Input==Data.Output)
		{
			Note=TEXT("Choose separate MIDI ports to avoid a feedback loop.");
			return;
		}
		FString Error;
		const bool Ready=bInput?Run->Midi.OpenInput(Data.Input,Error):Run->Midi.OpenOutput(Data.Output,Error);
		Note=Ready?(bInput?TEXT("MIDI input armed."):TEXT("MIDI output armed.")):Error;
	}
	++Generation;
}

void UTSAVTimeline::SetChase(bool bEnable)
{
	if (ControlledId().IsValid() || RecordingCamera()) return;
	if (bEnable && !Armed(true)) {Note=TEXT("Arm MIDI input to follow timecode."); return;}
	Pause();
	Run->HeldAt=0.;
	bChase=bEnable;
	Run->LastCode=-1;
	Run->bFullLocate=false;
	Run->Learning={};
	Note=bEnable?TEXT("Waiting for MIDI timecode."):TEXT("MIDI timecode chase off.");
}

void UTSAVTimeline::Learn(const FString& Action,FGuid Id)
{
	if (!Armed(true)) {Note=TEXT("Arm MIDI input to learn a control."); return;}
	if (Action==TEXT("Cue") && !FindCue(Id)) return;
	auto& B=Run->Learning;
	const bool Cancel=B.Action==Action && B.Id==Id;
	B={};
	if (Cancel) {Note=TEXT("MIDI Learn cancelled.");return;}
	B.Action=Action;
	B.Id=Id;
	Note=TEXT("Send a MIDI Note, CC or Program Change to assign the control.");
}

FString UTSAVTimeline::Binding(const FString& Action,FGuid Id) const
{
	if (Run->Learning.Action==Action && Run->Learning.Id==Id) return TEXT("Listening...");
	for (const auto& B : Data.Bindings)
		if (B.Action==Action && B.Id==Id) return TSAVTransport::MessageName(B.Status,B.Key);
	return TEXT("Learn");
}

void UTSAVTimeline::Forget(const FString& Action,FGuid Id)
{
	if (Run->Learning.Action==Action && Run->Learning.Id==Id) Run->Learning={};
	if (Data.Bindings.RemoveAll([&](const auto& B){return B.Action==Action && B.Id==Id;})) Changed();
	Note=TEXT("MIDI assignment cleared.");
}

bool UTSAVTimeline::DispatchMidi(const FTSAVTimelineCue& Cue)
{
	if (UTSAVOutputPolicy::Blocked(this,ETSAVOutput::Midi)) {Note=TEXT("Private rehearsal skipped MIDI out.");return false;}
	if (!Armed(false)) {Note=TEXT("MIDI output disarmed. Skipped / ")+Cue.Name; return false;}
	const int32 Channel=Cue.Channel-1;
	const int32 Key=(Channel<<7)|Cue.Data1;
	const uint8 Kind=Cue.Action==TEXT("Note")?0x90:Cue.Action==TEXT("CC")?0xb0:0xc0;
	FString Error;
	if (Kind==0x90 && Run->NoteEnds.Contains(Key))
	{
		if (!Run->Send(0x80|Channel,Cue.Data1,0,Error)) {Note=Error;return false;}
		Run->NoteEnds.Remove(Key);
	}
	if (!Run->Send(Kind|Channel,Cue.Data1,Kind==0xc0?0:Cue.Data2,Error)) {Note=Error;return false;}
	if (Kind==0x90) Run->NoteEnds.Add(Key,FPlatformTime::Seconds()+Cue.Gate);
	return true;
}

void UTSAVTimeline::ProcessMidi(const FTSAVMidiMessage& M,double Now)
{
	// A remote locate must never splice two unrelated time ranges into a take.
	if (RecordingCamera())
	{
		if (M.Status==0xfc) EndCameraMove();
		return;
	}
	if (ControlledId().IsValid())
	{
		if (M.Status==0xfc && RecordingMovement()) EndMovement();
		return;
	}
	if (M.Timecode>=0.)
	{
		if (!bChase) return;
		Run->LastPacket=Now;
		if (M.Status==0xf0)
		{
			// A full frame locates a stopped transport. Wait for running quarter frames.
			Release(true);
			Cursor=M.Timecode;
			EvaluateBlocking(true);
			EvaluateCameraMoves();
			bLocated=true;
			Run->LastCode=-1;
			Run->bFullLocate=true;
			Note=TEXT("MIDI locate. Waiting for running timecode.");
			return;
		}
		if (M.Status==0xf1 && (M.Data1>>4)==0)
		{
			if (bPlaying) Release(true);
			bLocated=true;
			Cursor=M.Timecode;
			EvaluateBlocking(true);
			EvaluateCameraMoves();
			Note=TEXT("Reverse timecode. Waiting for forward playback.");
		}
		else if (Run->bFullLocate && M.Timecode>=Cursor && M.Timecode-Cursor<.12)
		{
			// A complete running quarter-frame set arrives two frames after locate.
			// Include the downbeat at the locate, without replaying a skipped section.
			StartAt(Cursor,true);
		}
		else if (!bPlaying || FMath::Abs(M.Timecode-Cursor)>.25) StartAt(M.Timecode,true);
		Run->bFullLocate=false;
		Run->LastCode=M.Timecode;
		return;
	}
	if (M.Status==0xfc) {Pause();return;}
	if (M.Status==0xfa) {bChase=false;StartAt(0,true);return;}
	if (M.Status==0xfb) {Play();return;}
	const int32 Kind=M.Status&0xf0;
	const int32 Identity=(M.Status<<7)|M.Data1;
	if (Kind==0xb0)
	{
		if (!M.Data2) { Run->HighControllers.Remove(Identity); return; }
		if (Run->HighControllers.Contains(Identity)) return;
		Run->HighControllers.Add(Identity);
	}
	else if (Kind!=0xc0 && (Kind!=0x90 || !M.Data2)) return;
	const auto Matches=[&](const auto& B){return B.Status==M.Status && B.Key==M.Data1;};
	if (!Run->Learning.Action.IsEmpty())
	{
		auto Assign=Run->Learning;
		Run->Learning={};
		if (Assign.Action==TEXT("Cue") && !FindCue(Assign.Id)) return;
		Data.Bindings.RemoveAll([&](const auto& B){return Matches(B) || (B.Action==Assign.Action && B.Id==Assign.Id);});
		Assign.Status=M.Status;
		Assign.Key=M.Data1;
		Data.Bindings.Add(Assign);
		Note=TEXT("Assigned ")+TSAVTransport::MessageName(M.Status,M.Data1);
		Changed();
		return;
	}
	const auto* B=Data.Bindings.FindByPredicate(Matches);
	if (!B) return;
	if (B->Action==TEXT("Stop")) Stop();
	else if (B->Action==TEXT("Play")) Play();
	else if (B->Action==TEXT("Pause")) Pause();
	else if (B->Action==TEXT("Next")) Next();
	else if (const auto* C=FindCue(B->Id)) { bChase=false; StartAt(C->Seconds,true); }
}

#if !UE_BUILD_SHIPPING
bool UTSAVTimeline::VerifyTimeline(FString& Error)
{
	auto Fail=[&](const TCHAR* Reason){Error=FString(Reason)+TEXT(" / ")+Note; Restore({});return false;};
	if (!Data.Cues.IsEmpty() || !FApp::IsUnattended()) return false;
	double At=0.;
	SetRate(2997);
	if (Parse(TEXT("00:01:00;00"),At) || Parse(TEXT("00:01:00;01"),At) ||
		!Parse(TEXT("00:01:00;02"),At) || FMath::Abs(At-60.06)>.00001 || Format(At)!=TEXT("00:01:00;02") ||
		!Parse(TEXT("00:10:00;00"),At) || Format(At)!=TEXT("00:10:00;00")) return Fail(TEXT("Drop-frame position"));
	SetRate(25);
	if (!Parse(TEXT("01:20:40:12"),At) || Format(At)!=TEXT("01:20:40:12") || Parse(TEXT("00:00:00:25"),At))
		return Fail(TEXT("Frame entry"));
	auto Scenes=LightingChoices();
	auto Video=VideoChoices();
	auto* Show=ATSAVLightingShow::Find(GetWorld());
	if (!Show || Scenes.Num()!=3 || Video.Num()<2) return Fail(TEXT("Target discovery"));
	auto* Switcher=TSAVTransport::Router(GetWorld(),Video[0].SwitcherId);
	Scenes[1].Seconds=.5;
	Video[1].Seconds=.2;
	Video[1].Action=TEXT("Preview");
	auto Take=Video[1];
	Take.Id=FGuid::NewGuid();
	Take.Seconds=.4;
	Take.Action=TEXT("Cut");
	FTSAVTimelineCue Pulse;
	Pulse.Type=ETSAVCueType::Midi; Pulse.Action=TEXT("Note"); Pulse.Channel=4;
	auto CC=Pulse;
	CC.Id=FGuid::NewGuid(); CC.Seconds=.5; CC.Action=TEXT("CC"); CC.Data1=12; CC.Data2=64;
	auto Program=Pulse;
	Program.Id=FGuid::NewGuid(); Program.Seconds=1.; Program.Action=TEXT("Program");
	if (!Switcher || !SaveCue(Scenes[0]) || !SaveCue(Scenes[1]) || !SaveCue(Video[0]) || !SaveCue(Video[1]) ||
		!SaveCue(Take) || !SaveCue(Pulse) || !SaveCue(CC) || !SaveCue(Program)) return Fail(TEXT("Store cues"));
	Fire(Pulse.Id);
	if (!Run->Sent.IsEmpty() || !Run->NoteEnds.IsEmpty()) return Fail(TEXT("Disarmed output"));
	Run->bSimulate=true;
	Play();
	if (Show->GetCurrentCue()!=1 || Switcher->GetBusInputId(TEXT("Program"))!=Video[0].InputId ||
		Run->Sent.Num()!=1 || Run->Sent[0].Status!=0x93) return Fail(TEXT("Time zero"));
	AdvanceTo(.55);
	if (Run->Observations.Num()!=7 || Run->Observations[3].DelayMs<349.9 || !SyncReport().Contains(TEXT("Late")))
		return Fail(TEXT("Measured cue dispatch"));
	if (Show->GetCurrentCue()!=2 || Switcher->GetBusInputId(TEXT("Program"))!=Video[1].InputId ||
		Run->Sent.Num()!=2 || Run->Sent[1].Status!=0xb3 || Run->Sent[1].Data2!=64) return Fail(TEXT("Grouped cues"));
	Pause();
	if (!Run->NoteEnds.IsEmpty()) return Fail(TEXT("Pending note on pause"));
	Play();
	AdvanceTo(1.1);
	if (Run->Sent.Num()!=3 || Run->Sent.Last().Status!=0xc3) return Fail(TEXT("Resume once"));
	Stop();
	if (Run->Observations.Num()!=8) return Fail(TEXT("Retain pause and stop observations"));
	Run->bSimulate=false;
	Seek(.8);
	Play();
	if (!Run->Observations.IsEmpty()) return Fail(TEXT("Exclude locate recalls"));
	AdvanceTo(1.1);
	if (Run->Observations.Num()!=1 || Run->Observations[0].Problem.IsEmpty() || !SyncReport().Contains(TEXT("Skipped")))
		return Fail(TEXT("Disarmed report"));
	UE_LOG(LogTemp,Display,TEXT("TSAV_SYNC_REPORT_PASS delay=1 pause=1 locate=1 blocked=1"));
	Stop();
	Run->bSimulate=true;
	Seek(.8);
	Play();
	if (Run->Sent.Num()!=3 || Show->GetCurrentCue()!=2 || Switcher->GetBusInputId(TEXT("Program"))!=Video[1].InputId)
		return Fail(TEXT("Seek without replay"));
	Stop();
	const double Now=FPlatformTime::Seconds();
	Learn(TEXT("Cue"),Program.Id);
	ProcessMidi({0x91,42,120},Now);
	ProcessMidi({0x91,42,0},Now);
	if (bPlaying || Data.Bindings.Num()!=1) return Fail(TEXT("MIDI Learn"));
	ProcessMidi({0x91,42,120},Now);
	if (!bPlaying || Cursor!=1. || Run->Sent.Num()!=4) return Fail(TEXT("MIDI cue start"));
	Learn(TEXT("Pause"));
	ProcessMidi({0xb2,14,100},Now);
	ProcessMidi({0xb2,14,127},Now);
	if (!bPlaying) return Fail(TEXT("CC repeat"));
	ProcessMidi({0xb2,14,0},Now);
	ProcessMidi({0xb2,14,90},Now);
	if (bPlaying || !Data.Validate()) return Fail(TEXT("CC pause"));
	auto* Walker=FindPerformer(AddPerformer());
	if (!Walker) return Fail(TEXT("MIDI locate performer"));
	Walker->Keys.SetNum(2);
	Walker->Keys[0].Feet=Walker->Home;
	Walker->Keys[0].bCut=true;
	Walker->Keys[1].Seconds=1.;
	Walker->Keys[1].Feet=Walker->Home+FVector(100,0,0);
	const auto AtMark=[this,Walker](double Seconds)
	{
		for (TActorIterator<ATSAVPerformer> It(GetWorld()); It; ++It)
			if (It->GetActorLocation().Equals(Walker->Home+FVector(Seconds*100.,0,0),.05)) return true;
		return false;
	};
	SetChase(true);
	ProcessMidi({0xf0,0,0,.75},Now);
	if (bPlaying || Cursor!=.75 || !AtMark(.75)) return Fail(TEXT("Full-frame locate"));
	ProcessMidi({0xf1,0x70,0,.83},Now);
	if (!bPlaying || !bChase || Run->Sent.Num()!=4) return Fail(TEXT("Timecode follow"));
	ProcessMidi({0xf1,0,0,.5},Now);
	if (bPlaying || Cursor!=.5 || !AtMark(.5) || Run->Sent.Num()!=4) return Fail(TEXT("Reverse timecode"));
	ProcessMidi({0xf0,0,0,1.},Now);
	ProcessMidi({0xf1,0x70,0,1.08},Now);
	if (!bPlaying || Run->Sent.Num()!=5 || Run->Sent.Last().Status!=0xc3) return Fail(TEXT("MTC downbeat"));
	Run->LastPacket=Now-1.;
	Tick(0.f);
	if (bPlaying || !bChase || Run->Sent.Num()!=5) return Fail(TEXT("Lost timecode hold"));
	ProcessMidi({0xf1,0x70,0,1.20},Now);
	if (!bPlaying || !bChase || Run->Sent.Num()!=5) return Fail(TEXT("Timecode recovery"));
	ProcessMidi({0xfc},Now);
	if (bPlaying || bChase) return Fail(TEXT("MIDI Stop"));
	Restore({});
	Run->bSimulate=true;
	Pulse.Seconds=1.; Pulse.bHoldBefore=true;
	Program.Seconds=40.; Program.bFixedTime=true;
	Scenes[0].Seconds=6.; Scenes[0].bFixedTime=true;
	Scenes[1].Seconds=48.; Scenes[1].bFixedTime=true;
	if(!SaveCue(Pulse) || !SaveCue(Program) || !SaveCue(Scenes[0]) || !SaveCue(Scenes[1]))return Fail(TEXT("Hold setup"));
	Play();AdvanceTo(1.);
	if(!Holding() || !Run->Sent.IsEmpty())return Fail(TEXT("Early sting"));
	FixedCues(8.);
	if(!Holding() || Show->GetCurrentCue()!=1 || !FMath::IsNearlyEqual(Show->GetCueTime(),2.f) ||
		Cursor!=1. || !Run->Sent.IsEmpty()) return Fail(TEXT("Fixed lighting clock during hold"));
	Run->HeldAt-=45.;
	Play();AdvanceTo(3.5);
	if(Show->GetCurrentCue()!=2 || !FMath::IsNearlyEqual(Show->GetCueTime(),float(3.5+Run->Shift-48.),.001f))
		return Fail(TEXT("Fixed lighting clock after hold"));
	UE_LOG(LogTemp,Display,TEXT("TSAV_FIXED_LIGHT_PASS"));
	AdvanceTo(41.);
	if(Holding() || Run->Sent.Num()!=2 || Run->Sent[0].Status!=0xc3 || Run->Sent[1].Status!=0x93 ||
		Run->Shift<45. || Run->Conflicts!=2 || Run->Observations.Num()!=4)return Fail(TEXT("Hold or fixed duplicate"));
	UE_LOG(LogTemp,Display,TEXT("TSAV_HOLD_PASS"));
	Restore({});
	const FGuid Lead=AddPerformer(),Guest=AddPerformer();
	const FGuid Mic=GiveProp({},Lead,TEXT("Handheld microphone"));
	const FVector Home=PropPosition(Mic);
	Seek(2.);
	GiveProp(Mic,Guest,TEXT("Guest"));
	if(!Mic.IsValid() || !Data.Validate() || Data.Props.Num()!=1 || Home.Equals(PropPosition(Mic)))return Fail(TEXT("Prop handoff"));
	Seek(1.);
	if(!Home.Equals(PropPosition(Mic)))return Fail(TEXT("Prop rewind"));
	UE_LOG(LogTemp,Display,TEXT("TSAV_PROP_PASS"));
	Restore({});
	return true;
}
#endif
