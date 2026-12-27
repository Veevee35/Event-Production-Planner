// Copyright TSAV. All Rights Reserved.
#include "Timeline/TSAVTimeline.h"
#include "Timeline/TSAVTimelineAudio.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Framework/Application/SlateApplication.h"
#include "Imports/TSAVFilePicker.h"
#include "Lighting/TSAVLightingShow.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Project/TSAVProjectSubsystem.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVCalculation.h"
#include "Widgets/SWindow.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace TSAVSchedule
{
	static bool ValidRate(int32 Rate)
	{
		return Rate==24 || Rate==25 || Rate==2997 || Rate==30 || Rate==60;
	}
	static bool ValidCue(const FTSAVTimelineCue& C)
	{
		if ((C.bHoldBefore && C.bFixedTime) || !C.Id.IsValid() || C.Name.Len()>200 || C.Path.Len()>32767 || C.Action.Len()>32 ||
			!FMath::IsFinite(C.Seconds) || C.Seconds<0 || C.Seconds>=86400 || !FMath::IsFinite(C.Duration) ||
			!FMath::IsFinite(C.Volume) || !FMath::IsFinite(C.Gate)) return false;
		switch (C.Type)
		{
		case ETSAVCueType::Audio:
			return !C.Path.IsEmpty() && !FPaths::IsRelative(C.Path) && C.Duration>0 && C.Seconds+C.Duration<=86400 &&
				C.Volume>=0 && C.Volume<=1;
		case ETSAVCueType::Lighting:
			return C.SceneId.IsValid() && C.StackId.IsValid();
		case ETSAVCueType::Video:
			return C.SwitcherId.IsValid() && (C.Action==TEXT("Cut") || C.Action==TEXT("Auto") ||
				(C.InputId.IsValid() && (C.Action==TEXT("Program") || C.Action==TEXT("Preview") ||
				 C.Action==TEXT("Aux 1") || C.Action==TEXT("Aux 2"))));
		case ETSAVCueType::Midi:
			return (C.Action==TEXT("CC") || C.Action==TEXT("Program") ||
				(C.Action==TEXT("Note") && C.Data2>0 && C.Gate>=.01 && C.Gate<=60)) &&
				C.Channel>=1 && C.Channel<=16 && C.Data1>=0 && C.Data1<=127 && C.Data2>=0 && C.Data2<=127;
		default: return false;
		}
	}
}

bool FTSAVTimelineData::Validate() const
{
	if (Cues.Num()>20000 || Bindings.Num()>20004 || Input.Len()>512 || Output.Len()>512 ||
		!TSAVSchedule::ValidRate(FrameRate) || !ValidateBlocking() || !ValidateCameraMoves() || !ValidateTakes()) return false;
	TSet<FGuid> Ids;
	for (const auto& C : Cues)
	{
		if (!TSAVSchedule::ValidCue(C) || Ids.Contains(C.Id)) return false;
		Ids.Add(C.Id);
	}
	TSet<int32> Triggers;
	TSet<TPair<FString,FGuid>> Assignments;
	for (const auto& B : Bindings)
	{
		if (B.Status<0x90 || B.Status>0xcf || (B.Status&0xf0)==0xa0 || B.Key<0 || B.Key>127 ||
			Triggers.Contains(B.Status*128+B.Key)) return false;
		Triggers.Add(B.Status*128+B.Key);
		if (Assignments.Contains({B.Action,B.Id})) return false;
		Assignments.Add({B.Action,B.Id});
		if (B.Action==TEXT("Cue")) { if (!Ids.Contains(B.Id)) return false; }
		else if (B.Id.IsValid() || (B.Action!=TEXT("Play") && B.Action!=TEXT("Pause") && B.Action!=TEXT("Stop") && B.Action!=TEXT("Next"))) return false;
	}
	return true;
}

void UTSAVTimeline::Changed()
{
	++Generation;
	if (auto* GI=GetWorld()->GetGameInstance())
		if (auto* Project=GI->GetSubsystem<UTSAVProjectSubsystem>()) Project->MarkDirty();
}

const FTSAVTimelineCue* UTSAVTimeline::FindCue(FGuid Id) const
{
	return Data.Cues.FindByPredicate([Id](const auto& C){return C.Id==Id;});
}

bool UTSAVTimeline::SaveCue(FTSAVTimelineCue Cue)
{
	if (bPlaying || bChase) { Note=TEXT("Pause playback and timecode chase before editing cues."); return false; }
	if (!Cue.Id.IsValid()) Cue.Id=FGuid::NewGuid();
	if (Data.CameraTracks.ContainsByPredicate([&Cue](const auto& Track){return Track.Id==Cue.Id;})) return false;
	Cue.Name=Cue.Name.TrimStartAndEnd().Left(200);
	if (!TSAVSchedule::ValidCue(Cue)) { Note=TEXT("Check the cue target, time, volume and MIDI values."); return false; }
	auto* Prior=Data.Cues.FindByPredicate([&](const auto& C){return C.Id==Cue.Id;});
	if (!Prior && Data.Cues.Num()>=20000) { Note=TEXT("This timeline already has 20,000 cues."); return false; }
	if (Prior) *Prior=MoveTemp(Cue);
	else Data.Cues.Add(MoveTemp(Cue));
	Data.Cues.StableSort([](const auto& A,const auto& B){return A.Seconds<B.Seconds;});
	bLocated=true;
	Note=TEXT("Cue updated. Save the event to keep the timeline.");
	Changed();
	return true;
}

bool UTSAVTimeline::RemoveCue(FGuid Id)
{
	if (bPlaying || bChase) { Note=TEXT("Pause playback and timecode chase before removing cues."); return false; }
	if (!Data.Cues.RemoveAll([Id](const auto& C){return C.Id==Id;})) return false;
	Forget(TEXT("Cue"),Id);
	bLocated=true;
	Note=TEXT("Cue removed.");
	Changed();
	return true;
}

bool UTSAVTimeline::ImportAudio(FTSAVTimelineCue& Cue)
{
	if (bPlaying || bChase) { Note=TEXT("Pause playback and turn off timecode chase to import audio."); return false; }
	FString File;
#if PLATFORM_WINDOWS
	if (FApp::IsUnattended() || !FSlateApplication::IsInitialized()) return false;
	auto Window=FSlateApplication::Get().GetActiveTopLevelWindow();
	WCHAR Filename[32768]={};
	OPENFILENAMEW Pick={};
	Pick.lStructSize=sizeof(Pick);
	if (Window && Window->GetNativeWindow()) Pick.hwndOwner=static_cast<HWND>(Window->GetNativeWindow()->GetOSWindowHandle());
	Pick.lpstrFile=Filename;
	Pick.nMaxFile=UE_ARRAY_COUNT(Filename);
	Pick.lpstrTitle=L"Choose a local audio file or a movie with audio";
	Pick.lpstrFilter=L"Audio and movies\0*.mp3;*.wav;*.mov;*.m4a;*.aac;*.mp4;*.wma;*.wmv;*.flac;*.aif;*.aiff;*.ogg;*.mkv;*.m4v;*.avi;*.opus;*.webm\0All files\0*.*\0";
	Pick.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST;
	if (!::GetOpenFileNameW(&Pick)) return false;
	File=Filename;
#elif PLATFORM_MAC || PLATFORM_LINUX
	if (!TSAVFiles::Choose(File,Note)) return false;
#endif
	FPaths::NormalizeFilename(File);
	double Duration=0;
	if (!FTSAVTimelineAudio::Probe(File,Duration,Note)) return false;
	Cue.Type=ETSAVCueType::Audio;
	Cue.Path=File;
	Cue.Duration=Duration;
	Cue.Name=FPaths::GetBaseFilename(File);
	return true;
}

TArray<FTSAVTimelineCue> UTSAVTimeline::LightingChoices() const
{
	TArray<FTSAVTimelineCue> Out;
	const auto* Show=ATSAVLightingShow::Find(GetWorld());
	if (!Show) return Out;
	const auto& Book=Show->GetData();
	for (int32 I=0; I<Show->GetStackCount(); ++I)
	{
		const auto& Stack=I==Book.SelectedStack ? static_cast<const FTSAVLightingStack&>(Book) :
			Book.OtherStacks[I-(I>Book.SelectedStack?1:0)];
		for (const auto& Scene : Stack.Cues)
		{
			auto& C=Out.AddDefaulted_GetRef();
			C.Type=ETSAVCueType::Lighting;
			C.StackId=Stack.StackId;
			C.SceneId=Scene.SceneId;
			C.Name=FString::Printf(TEXT("%s / %02d  %s"),*Stack.StackName,Scene.Number,*Scene.Name);
			C.Duration=Scene.DelaySeconds+Scene.FadeSeconds;
		}
	}
	return Out;
}

TArray<FTSAVTimelineCue> UTSAVTimeline::VideoChoices() const
{
	TArray<FTSAVTimelineCue> Out;
	for (TActorIterator<ATSAVVideoSwitcher> It(GetWorld()); It; ++It)
	{
		const auto* Tag=It->FindComponentByClass<UTSAVSceneObjectComponent>();
		const auto Desk=Tag && !Tag->DisplayName.IsEmpty() ? Tag->DisplayName.ToString() : It->GetName();
		const int32 Before=Out.Num();
		for (const auto& Source : It->Inputs)
		{
			if (Source.NotesOwnerId.IsValid() || !Source.InputId.IsValid()) continue;
			auto& C=Out.AddDefaulted_GetRef();
			C.Type=ETSAVCueType::Video;
			C.SwitcherId=It->SwitcherId;
			C.InputId=Source.InputId;
			C.Name=Desk+TEXT(" / ")+Source.Label.ToString();
			C.Action=TEXT("Program");
		}
		if (Out.Num()==Before)
		{
			auto& C=Out.AddDefaulted_GetRef();
			C.Type=ETSAVCueType::Video;
			C.SwitcherId=It->SwitcherId;
			C.Name=Desk+TEXT(" / No inputs");
			C.Action=TEXT("Cut");
		}
	}
	return Out;
}

double UTSAVTimeline::Length() const
{
	double End=60.;
	for(const auto& P:Data.Props) if(!P.Keys.IsEmpty())End=FMath::Max(End,P.Keys.Last().Seconds+5.);
	for (const auto& Cue : Data.Cues) End=FMath::Max(End,Cue.Seconds+FMath::Max(0.,Cue.Duration)+10.);
	for (const auto& Track : Data.Performers)
		if (!Track.Keys.IsEmpty()) End=FMath::Max(End,Track.Keys.Last().Seconds+5.);
	for (const auto& Track : Data.CameraTracks)
		if (!Track.Keys.IsEmpty()) End=FMath::Max(End,Track.Keys.Last().Seconds+5.);
	return FMath::Min(86400.,End);
}

void UTSAVTimeline::SetRate(int32 Value)
{
	if (!TSAVSchedule::ValidRate(Value) || Rate()==Value) return;
	Data.FrameRate=Value;
	Changed();
}

FString UTSAVTimeline::Format(double Seconds) const
{
	const bool Drop=Rate()==2997;
	const int32 Fps=Drop?30:Rate();
	int32 Frames=FMath::FloorToInt(FMath::Clamp(Seconds,0.,86400.)*(Drop?30000./1001.:double(Fps))+1.e-6);
	if (Drop)
	{
		const int32 Remainder=Frames%17982;
		Frames+=18*(Frames/17982)+2*FMath::Max(0,(Remainder-2)/1798);
	}
	const int32 Whole=Frames/Fps;
	return FString::Printf(TEXT("%02d:%02d:%02d%c%02d"),Whole/3600,(Whole/60)%60,Whole%60,Drop?';':':',Frames%Fps);
}

bool UTSAVTimeline::Parse(const FString& Text,double& Out) const
{
	auto Value=Text.TrimStartAndEnd();
	if (Value.Len()>100 || Value.IsEmpty()) return false;
	if (!Value.Contains(TEXT(":")))
		return TSAVCalc::Evaluate(Value,Cursor,Out) && Out>=0. && Out<86400.;
	TArray<FString> Parts;
	Value.Replace(TEXT(";"),TEXT(":")).ParseIntoArray(Parts,TEXT(":"),false);
	if (Parts.Num()<2 || Parts.Num()>4) return false;
	for (int32 I=0; I<Parts.Num(); ++I)
	{
		if (Parts[I].IsEmpty() || Parts[I].Len()>10) return false;
		for (TCHAR Ch : Parts[I]) if (!FChar::IsDigit(Ch) &&
			!(Parts.Num()<4 && I==Parts.Num()-1 && Ch=='.')) return false;
	}
	const int32 H=Parts.Num()>2?FCString::Atoi(*Parts[0]):0;
	const int32 M=FCString::Atoi(*Parts[Parts.Num()==2?0:1]);
	double S=0;
	if (!LexTryParseString(S,*Parts[Parts.Num()==2?1:2]) || !FMath::IsFinite(S) ||
		H<0 || H>=24 || M<0 || M>=60 || S<0 || S>=60) return false;
	const int32 F=Parts.Num()==4 ? FCString::Atoi(*Parts[3]) : 0;
	Out=3600.*H+60.*M+S;
	if (Parts.Num()==4 && Rate()==2997)
	{
		if (F<0 || F>=30 || (M%10!=0 && S==0 && F<2)) return false;
		const int32 Minutes=H*60+M;
		Out=(Out*30.+F-2*(Minutes-Minutes/10))*1001./30000.;
	}
	else
	{
		if (F<0 || F>=Rate()) return false;
		Out+=double(F)/Rate();
	}
	return Out<86400.;
}
