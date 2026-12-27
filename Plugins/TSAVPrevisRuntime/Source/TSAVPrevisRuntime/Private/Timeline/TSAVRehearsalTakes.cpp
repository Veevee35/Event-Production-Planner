// Copyright TSAV. All Rights Reserved.
#include "Timeline/TSAVTimeline.h"

namespace TSAVTakes
{
	constexpr int32 MaxAlternates=32;
	constexpr int32 MaxStored=1000000;

	template<class T> static int64 Stored(const T& Tracks)
	{
		int64 Count=0;
		for (const auto& Row:Tracks)
			for (const auto& Take:Row.Alternates) Count+=Take.Keys.Num();
		return Count;
	}
	template<class T> static bool Used(const T& Row,const FString& Name)
	{
		return Row.Alternates.ContainsByPredicate([&](const auto& Take){return Take.Name.Equals(Name,ESearchCase::IgnoreCase);});
	}
	template<class T> static bool Archive(T& Row)
	{
		if (Row.Keys.IsEmpty()) return true;
		if (Row.Alternates.Num()>=MaxAlternates) return false;
		auto& Old=Row.Alternates.AddDefaulted_GetRef();
		Old.Keys=Row.Keys;
		Old.Name=Row.ActiveTake;
		int32 Number=Row.Alternates.Num()+1;
		do Row.ActiveTake=FString::Printf(TEXT("Take %d"),Number++); while (Used(Row,Row.ActiveTake));
		return true;
	}
	template<class T,class Fn> static bool WithTrack(FTSAVTimelineData& Data,FGuid Id,T& Error,Fn Change)
	{
		const auto Match=[Id](const auto& Row){return Row.Id==Id;};
		if (auto* Row=Data.CameraTracks.FindByPredicate(Match)) return Change(*Row);
		if (auto* Row=Data.Performers.FindByPredicate(Match)) return Change(*Row);
		Error=TEXT("Choose a movement track first.");
		return false;
	}

	template<class T> static bool Valid(const T& Rows)
	{
		if (Stored(Rows)>MaxStored) return false;
		for (const auto& Row:Rows)
		{
			if (Row.ActiveTake.Len()>80 || Row.ActiveTake.TrimStartAndEnd().IsEmpty() ||
				Row.Alternates.Num()>MaxAlternates) return false;
			TSet<FString> Names={Row.ActiveTake.ToLower()};
			for (const auto& Alt:Row.Alternates)
			{
				if (Alt.Keys.IsEmpty() || Alt.Name.Len()>80 || Alt.Name.TrimStartAndEnd().IsEmpty() ||
					Names.Contains(Alt.Name.ToLower())) return false;
				Names.Add(Alt.Name.ToLower());
				// Reuse the checks for active movement without recursively validating archives.
				FTSAVTimelineData Temp;
				if constexpr (std::is_same_v<std::decay_t<decltype(Row)>,FTSAVCameraTrack>)
				{
					auto& Check=Temp.CameraTracks.AddDefaulted_GetRef();
					Check.Id=Row.Id; Check.Name=Row.Name; Check.Keys=Alt.Keys;
					if (!Temp.ValidateCameraMoves()) return false;
				}
				else
				{
					auto& Check=Temp.Performers.AddDefaulted_GetRef();
					Check.Name=Row.Name; Check.Keys=Alt.Keys;
					if (!Temp.ValidateBlocking()) return false;
				}
			}
		}
		return true;
	}
}

bool FTSAVTimelineData::ValidateTakes() const
{
	for (const auto& Row:CameraTracks)
		if (Row.Keys.IsEmpty() && Row.Alternates.IsEmpty()) return false;
	return TSAVTakes::Valid(CameraTracks) && TSAVTakes::Valid(Performers);
}

bool UTSAVTimeline::ArchiveMovementTake(FTSAVPerformerTrack& Row)
{
	if (TSAVTakes::Stored(Data.Performers)+Row.Keys.Num()<=TSAVTakes::MaxStored && TSAVTakes::Archive(Row)) return true;
	Note=TEXT("Remove an alternate take before recording again.");
	return false;
}

bool UTSAVTimeline::ArchiveCameraTake(FTSAVCameraTrack& Row)
{
	if (TSAVTakes::Stored(Data.CameraTracks)+Row.Keys.Num()<=TSAVTakes::MaxStored && TSAVTakes::Archive(Row)) return true;
	Note=TEXT("Remove an alternate take before recording again.");
	return false;
}

bool UTSAVTimeline::SelectTake(FGuid Id,int32 Index)
{
	if (!CanEditCast() || ControlledId().IsValid() || RecordingCamera()) return false;
	const bool Ok=TSAVTakes::WithTrack(Data,Id,Note,[&](auto& Row){
		if (!Row.Alternates.IsValidIndex(Index)) return false;
		auto& Alt=Row.Alternates[Index];
		Swap(Row.ActiveTake,Alt.Name);
		Swap(Row.Keys,Alt.Keys);
		// A cleared row has no prior keys to archive. Check the aggregate
		// active-track limits before removing the empty placeholder.
		const bool bWasEmpty=Alt.Keys.IsEmpty();
		const bool bValid=bWasEmpty ? Data.ValidateBlocking() && Data.ValidateCameraMoves() : Data.Validate();
		if (!bValid)
		{
			Swap(Row.ActiveTake,Alt.Name);
			Swap(Row.Keys,Alt.Keys);
			Note=TEXT("This take exceeds the remaining sample capacity.");
			return false;
		}
		if (bWasEmpty) Row.Alternates.RemoveAt(Index);
		Note=TEXT("Active take: ")+Row.ActiveTake;
		return true;
	});
	if (Ok) {EvaluateBlocking(true);EvaluateCameraMoves();Changed();}
	return Ok;
}

bool UTSAVTimeline::NameTake(FGuid Id,const FString& Name)
{
	const auto Clean=Name.TrimStartAndEnd();
	if (Clean.IsEmpty() || Clean.Len()>80 || !CanEditCast() || RecordingCamera()) return false;
	const bool Ok=TSAVTakes::WithTrack(Data,Id,Note,[&](auto& Row){
		if (TSAVTakes::Used(Row,Clean)) {Note=TEXT("Choose a different name on this track."); return false;}
		Row.ActiveTake=Clean;
		return true;
	});
	if (Ok) Changed();
	return Ok;
}

bool UTSAVTimeline::DeleteTake(FGuid Id,int32 Index)
{
	if (!CanEditCast() || RecordingCamera()) return false;
	const bool Ok=TSAVTakes::WithTrack(Data,Id,Note,[&](auto& Row){
		if (!Row.Alternates.IsValidIndex(Index)) return false;
		Row.Alternates.RemoveAt(Index);
		return true;
	});
	if (Ok)
	{
		Data.CameraTracks.RemoveAll([](const auto& Row){return Row.Keys.IsEmpty() && Row.Alternates.IsEmpty();});
		Note=TEXT("Alternate take removed.");
		Changed();
	}
	return Ok;
}
