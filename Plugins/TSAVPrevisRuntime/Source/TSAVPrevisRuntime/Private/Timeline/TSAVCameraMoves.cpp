// Copyright TSAV. All Rights Reserved.
#include "Timeline/TSAVTimeline.h"
#include "Algo/BinarySearch.h"
#include "EngineUtils.h"
#include "Video/TSAVCameraActor.h"

namespace TSAVCameraMoves
{
	constexpr int32 MaxTracks=128;
	constexpr int32 MaxSamples=1000000;
	constexpr double Interval=1./30.;
	constexpr double Epsilon=1.e-6;

	static bool Valid(const FTSAVCameraKey& K)
	{
		return K.Seconds>=0. && K.Seconds<=86400. && K.Pan>=-180. && K.Pan<=180. &&
			K.Tilt>=-90. && K.Tilt<=90. && K.Focal>=1. && K.Focal<=2000. && K.Zoom>=0. && K.Zoom<=1. &&
			K.Aperture>=.7 && K.Aperture<=64. && K.Focus>=1. && K.Focus<=1000000.;
	}

	static bool SameShot(const FTSAVCameraKey& A,const FTSAVCameraKey& B)
	{
		return A.Pan==B.Pan && A.Tilt==B.Tilt && A.Focal==B.Focal && A.Zoom==B.Zoom &&
			A.Aperture==B.Aperture && A.Focus==B.Focus;
	}

	// A cut starts a new take. Before the first take and in any gap, hold a
	// single pose instead of drifting toward the next opening frame.
	static FTSAVCameraKey At(const TArray<FTSAVCameraKey>& Keys,double Time,bool bPTZ)
	{
		const int32 Right=Algo::UpperBoundBy(Keys,Time,&FTSAVCameraKey::Seconds);
		auto K=Keys[FMath::Max(0,Right-1)];
		if (Right>0 && Right<Keys.Num() && !Keys[Right].bCut)
		{
			const auto& B=Keys[Right];
			const double Alpha=(Time-K.Seconds)/(B.Seconds-K.Seconds);
			// A PTZ cannot cross its physical pan stops. A rotating head can
			// follow the short path across the 180-degree wrap.
			K.Pan=bPTZ ? FMath::Lerp(K.Pan,B.Pan,Alpha) :
				FRotator::NormalizeAxis(K.Pan+FMath::FindDeltaAngleDegrees(K.Pan,B.Pan)*Alpha);
			K.Tilt=FMath::Lerp(K.Tilt,B.Tilt,Alpha);
			K.Focal=FMath::Lerp(K.Focal,B.Focal,Alpha);
			K.Zoom=FMath::Lerp(K.Zoom,B.Zoom,Alpha);
			K.Aperture=FMath::Lerp(K.Aperture,B.Aperture,Alpha);
			K.Focus=FMath::Lerp(K.Focus,B.Focus,Alpha);
		}
		K.Seconds=Time;
		K.bCut=false;
		return K;
	}

	// Insert samples just outside the punch when it splits a long interpolated
	// move. Keep the original data untouched until the replacement fits.
	static bool Splice(TArray<FTSAVCameraKey>& Keys,TArray<FTSAVCameraKey>& Take,bool bPTZ,int32 Capacity)
	{
		const double Begin=Take[0].Seconds, End=Take.Last().Seconds;
		const int32 Left=Algo::LowerBoundBy(Keys,Begin-Epsilon,&FTSAVCameraKey::Seconds);
		const int32 Right=Algo::UpperBoundBy(Keys,End+Epsilon,&FTSAVCameraKey::Seconds);
		const bool bBefore=Left>0 && Left<Keys.Num() && !Keys[Left].bCut && Begin-Keys[Left-1].Seconds>Interval;
		const bool bAfter=Right>0 && Right<Keys.Num() && !Keys[Right].bCut && Keys[Right].Seconds-End>Interval;
		const int32 Count=Left+Take.Num()+Keys.Num()-Right+int32(bBefore)+int32(bAfter);
		if (Count>Capacity) return false;
		TArray<FTSAVCameraKey> New;
		New.Reserve(Count);
		if (Left>0) New.Append(Keys.GetData(),Left);
		if (bBefore) New.Add(At(Keys,Begin-Interval,bPTZ));
		Take[0].bCut=true;
		New.Append(Take);
		const int32 Resume=New.Num();
		if (bAfter) New.Add(At(Keys,End+Interval,bPTZ));
		if (Right<Keys.Num()) New.Append(Keys.GetData()+Right,Keys.Num()-Right);
		if (New.IsValidIndex(Resume)) New[Resume].bCut=true;
		Keys=MoveTemp(New);
		return true;
	}
}

struct UTSAVTimeline::FCameraRun
{
	TWeakObjectPtr<ATSAVCameraActor> Actor;
	FGuid Id;
	ETSAVLensPreset InitialLens=ETSAVLensPreset::Custom;
	TArray<FTSAVCameraKey> Pending;
};

bool FTSAVTimelineData::ValidateCameraMoves() const
{
	if (CameraTracks.Num()>TSAVCameraMoves::MaxTracks) return false;
	if (CameraTracks.IsEmpty()) return true;
	TSet<FGuid> Seen;
	for (const auto& Row : Performers) Seen.Add(Row.Id);
	for (const auto& Cue : Cues) Seen.Add(Cue.Id);
	int32 Count=0;
	for (const auto& Row : CameraTracks)
	{
		if (!Row.Id.IsValid() || Seen.Contains(Row.Id) || Row.Name.TrimStartAndEnd().IsEmpty() || Row.Name.Len()>200 ||
			Row.Keys.Num()<2 || !Row.Keys[0].bCut) return false;
		Seen.Add(Row.Id);
		Count+=Row.Keys.Num();
		if (Count>TSAVCameraMoves::MaxSamples) return false;
		double Last=-1.;
		for (const auto& K : Row.Keys)
		{
			if (!TSAVCameraMoves::Valid(K) || K.Seconds<=Last) return false;
			Last=K.Seconds;
		}
	}
	return true;
}

FGuid UTSAVTimeline::RecordingCameraId() const
{
	return CameraRecording?CameraRecording->Id:FGuid();
}

void UTSAVTimeline::EvaluateCameraMoves()
{
	if (Data.CameraTracks.IsEmpty()) return;
	const FGuid Live=RecordingCameraId();
	// Resolve saved source IDs against the current world, including replacements
	// after load or undo. Missing cameras retain their takes for later recovery.
	for (TActorIterator<ATSAVCameraActor> It(GetWorld()); It; ++It)
	{
		const FGuid Id=It->CameraId;
		if (Id==Live) continue;
		const auto* Row=Data.CameraTracks.FindByPredicate([Id](const auto& Track){return Track.Id==Id;});
		if (Row && !Row->Keys.IsEmpty())
			It->ApplyCameraKey(TSAVCameraMoves::At(Row->Keys,Cursor,It->IsPTZ()));
	}
}

bool UTSAVTimeline::CaptureCameraMove(bool bForce)
{
	auto* Camera=CameraRecording->Actor.Get();
	if (!Camera || Camera->CameraId!=CameraRecording->Id) return false;
	auto& Samples=CameraRecording->Pending;
	if (!bForce && !Samples.IsEmpty() && Cursor-Samples.Last().Seconds<TSAVCameraMoves::Interval-TSAVCameraMoves::Epsilon)
		return true;
	FTSAVCameraKey K;
	K.Seconds=Cursor;
	Camera->CaptureCameraKey(K);
	if (!TSAVCameraMoves::Valid(K)) return false;
	if (Samples.Num()>=2)
	{
		// Preserve the first and last samples of each stationary interval.
		if (Cursor-Samples.Last().Seconds<=TSAVCameraMoves::Epsilon ||
			(TSAVCameraMoves::SameShot(K,Samples.Last()) && TSAVCameraMoves::SameShot(K,Samples.Last(1))))
		{
			Samples.Last()=K;
			return true;
		}
	}
	if (!Samples.IsEmpty() && Cursor-Samples.Last().Seconds<=TSAVCameraMoves::Epsilon) return true;
	if (Samples.Num()>=TSAVCameraMoves::MaxSamples) return false;
	Samples.Add(K);
	return true;
}

bool UTSAVTimeline::BeginCameraMove(ATSAVCameraActor* Camera)
{
	if (!IsValid(Camera) || Camera->GetWorld()!=GetWorld() || !Camera->CameraId.IsValid() ||
		bPlaying || bChase || RecordingCamera() || ControlledId().IsValid() || Cursor>=86399.999)
	{
		Note=TEXT("Pause playback, leave Blocking and choose a camera before recording.");
		return false;
	}
	if (Data.CameraTracks.Num()>=TSAVCameraMoves::MaxTracks &&
		!Data.CameraTracks.ContainsByPredicate([Camera](const auto& Row){return Row.Id==Camera->CameraId;}))
	{
		Note=TEXT("Camera track limit reached.");
		return false;
	}
	if (FindCue(Camera->CameraId) || FindPerformer(Camera->CameraId))
	{
		Note=TEXT("The camera and another timeline row share an ID.");
		return false;
	}
	CameraRecording=MakeShared<FCameraRun>();
	CameraRecording->Actor=Camera;
	CameraRecording->Id=Camera->CameraId;
	CameraRecording->InitialLens=Camera->LensPreset;
	if (!CaptureCameraMove(true))
	{
		CameraRecording.Reset();
		Note=TEXT("Check the camera and lens settings before recording.");
		return false;
	}
	Play();
	if (!bPlaying) {CameraRecording.Reset();return false;}
	Note=TEXT("Recording a camera move. Other tracks follow the timeline.");
	++Generation;
	return true;
}

void UTSAVTimeline::EndCameraMove(bool bKeep)
{
	if (!RecordingCamera()) return;
	const bool bComplete=bKeep && CaptureCameraMove(true);
	auto Session=MoveTemp(CameraRecording);
	Release(false);
	auto& Take=Session->Pending;
	const auto* Camera=Session->Actor.Get();
	if (bComplete && Camera && Take.Num()>=2)
	{
		int32 Capacity=TSAVCameraMoves::MaxSamples;
		FTSAVCameraTrack* Target=nullptr;
		for (auto& Row : Data.CameraTracks)
			if (Row.Id==Session->Id) Target=&Row;
			else Capacity-=Row.Keys.Num();
		FTSAVCameraTrack New;
		if (TSAVCameraMoves::Splice(Target?Target->Keys:New.Keys,Take,Camera->IsPTZ(),Capacity))
		{
			if (!Target) Target=&Data.CameraTracks.Add_GetRef(MoveTemp(New));
			Target->Id=Session->Id;
			Target->Name=Camera->GetTSAVVideoSourceName().ToString().TrimStartAndEnd().Left(200);
			if (Target->Name.IsEmpty()) Target->Name=TEXT("Camera");
			Note=TEXT("Camera move recorded. Save the event to keep it.");
			Changed();
			return;
		}
	}
	Seek(Take[0].Seconds);
	if (auto* Actor=Session->Actor.Get(); Actor && Actor->CameraId==Session->Id)
	{
		// Restoring focal length can itself switch a prime to Custom. Restore
		// the original preset after the optical values and head pose are back.
		Actor->ApplyCameraKey(Take[0]);
		Actor->LensPreset=Session->InitialLens;
	}
	Note=!bKeep ? TEXT("Camera take discarded. Previous moves preserved.") :
		Take.Num()<2 ? TEXT("Take too short. Previous moves preserved.") : TEXT("Unable to keep the camera take. Previous moves preserved.");
	++Generation;
}

bool UTSAVTimeline::ClearCameraMoves(FGuid Id)
{
	if (bPlaying || bChase || ControlledId().IsValid() ||
		!Data.CameraTracks.RemoveAll([Id](const auto& Row){return Row.Id==Id;})) return false;
	Note=TEXT("Camera moves cleared.");
	Changed();
	return true;
}

bool UTSAVTimeline::ShiftCameraMoves(FGuid Id,double NewStart)
{
	auto* Row=Data.CameraTracks.FindByPredicate([Id](const auto& Item){return Item.Id==Id;});
	if (bPlaying || bChase || ControlledId().IsValid() || !Row || Row->Keys.IsEmpty() ||
		!FMath::IsFinite(NewStart) || NewStart<0. || NewStart>=86400.) return false;
	const double Offset=NewStart-Row->Keys[0].Seconds;
	if (Row->Keys.Last().Seconds+Offset>86400.) {Note=TEXT("Camera moves must fit within one day.");return false;}
	for (auto& K : Row->Keys) K.Seconds+=Offset;
	Row->Keys[0].Seconds=NewStart;
	EvaluateCameraMoves();
	Note=TEXT("Camera moves retimed.");
	Changed();
	return true;
}
