// Copyright TSAV. All Rights Reserved.
#include "Project/TSAVProjectSubsystem.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"

bool FTSAVVenuePatch::Valid() const
{
	if (Blocks.Num()>4096) return false;
	TArray<FIntVector> Sorted=Blocks;
	Sorted.Sort([](const FIntVector& A,const FIntVector& B){return A.X==B.X ? A.Y<B.Y : A.X<B.X;});
	FIntVector Previous(0,0,0);
	for (auto R:Sorted)
	{
		if (R.X<1 || R.X>63999 || R.Y<1 || R.Y>R.Z || R.Z>512 || (Previous.X==R.X && Previous.Z>=R.Y)) return false;
		Previous=R;
	}
	return true;
}

FTSAVVenuePatch* FTSAVVenuePatch::For(UWorld* World)
{
	if (World && World->GetGameInstance())
		if (auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>()) return &Project->Venue;
	return nullptr;
}

void FTSAVVenuePatch::Append(UWorld* World,TArray<TSAVDMXPatchPlan::FRange>& Occupied)
{
	if (auto* Venue=For(World)) for (const FIntVector& B:Venue->Blocks)
		Occupied.Add({NAME_None,TEXT("venue reservation"),B.X,B.Y,B.Z-B.Y+1});
}

void FTSAVVenuePatch::Reserve(UWorld* World,TArray<FIntPoint>& Used)
{
	if (auto* Venue=For(World)) for (const FIntVector& B:Venue->Blocks)
		Used.Emplace((B.X-1)*512+B.Y-1,(B.X-1)*512+B.Z);
}

bool FTSAVVenuePatch::Skip(UWorld* World,int32 Span,int32& Universe,int32& Address)
{
	if (Span<1 || Span>512 || Universe<1 || Address<1) return false;
	auto* Venue=For(World);
	while (Universe<=63999)
	{
		if (Address+Span-1>512) { ++Universe; Address=1; continue; }
		const int32 Before=Address;
		if (Venue) for (const FIntVector& B:Venue->Blocks)
			if (B.X==Universe && Address<=B.Z && Address+Span>B.Y) Address=B.Z+1;
		if (Address==Before) return true;
	}
	return false;
}
