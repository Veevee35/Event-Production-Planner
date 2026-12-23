// Copyright TSAV. All Rights Reserved.
#include "TSAVDMXFixture.h"
#include "TSAVGobo.h"
#include "Dom/JsonObject.h"

const FTSAVCustomGobo* ATSAVDMXFixture::FindCustomGobo(float Normalized) const
{
	if (CustomGobos.IsEmpty() || !FMath::IsFinite(Normalized)) return nullptr;
	const int32 Byte=FMath::RoundToInt(FMath::Clamp(Normalized,0.f,1.f)*255.f);
	for (const auto& Item : CustomGobos)
		if (Byte>=Item.First && Byte<=Item.Last) return &Item;
	return nullptr;
}

bool FTSAVCustomGobo::Replace(TArray<FTSAVCustomGobo>& Slots,const FTSAVCustomGobo& Entry,FString& Error)
{
	if (Entry.First<0 || Entry.Last>255 || Entry.Last<Entry.First || Entry.Name.IsEmpty() || Entry.Name.Len()>100 ||
		Entry.Name.Contains(TEXT("\n")) || Entry.Name.Contains(TEXT("\r")))
	{
		Error=TEXT("Enter a gobo name and an inclusive DMX range from 0 to 255.");
		return false;
	}
	int32 Index=INDEX_NONE;
	int64 Length=Entry.SVG.Len();
	for (int32 I=0;I<Slots.Num();++I)
	{
		const auto& Old=Slots[I];
		if (Old.First==Entry.First && Old.Last==Entry.Last) { Index=I; continue; }
		if (Entry.First<=Old.Last && Entry.Last>=Old.First)
		{
			Error=FString::Printf(TEXT("Overlaps %s (%d-%d). Use its exact range to replace it or remove that slot first."),*Old.Name,Old.First,Old.Last);
			return false;
		}
		Length+=Old.SVG.Len();
	}
	if ((Index==INDEX_NONE && Slots.Num()>=64) || Length>2097152)
	{
		Error=TEXT("A fixture can hold 64 gobos and up to 2 MB of SVG text. Simplify paths or remove unused slots.");
		return false;
	}
	if (!TSAVGobo::Validate(Entry.SVG,Error)) return false;
	if (Index!=INDEX_NONE) Slots[Index]=Entry;
	else Slots.Add(Entry);
	Slots.Sort([](const auto& A,const auto& B){return A.First<B.First;});
	return true;
}

void FTSAVCustomGobo::Encode(FJsonObject& Object,const TArray<FTSAVCustomGobo>& Slots)
{
	TArray<TSharedPtr<FJsonValue>> Items;
	for (const auto& Entry:Slots)
	{
		const auto Row=MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("first"),Entry.First);
		Row->SetNumberField(TEXT("last"),Entry.Last);
		Row->SetStringField(TEXT("name"),Entry.Name);
		Row->SetStringField(TEXT("svg"),Entry.SVG);
		Items.Add(MakeShared<FJsonValueObject>(Row));
	}
	Object.SetArrayField(TEXT("customGobos"),MoveTemp(Items));
}

bool FTSAVCustomGobo::Decode(const FJsonObject& Object,TArray<FTSAVCustomGobo>& Out,FString& Error)
{
	const TArray<TSharedPtr<FJsonValue>>* Items=nullptr;
	Error=TEXT("Invalid gobo wheel. Check the DMX ranges, names and SVG artwork.");
	if (!Object.TryGetArrayField(TEXT("customGobos"),Items) || Items->Num()>64) return false;
	TArray<FTSAVCustomGobo> Staged;
	for (const auto& Item:*Items)
	{
		if (!Item.IsValid() || Item->Type!=EJson::Object) return false;
		const auto Row=Item->AsObject();
		double A,B;
		FTSAVCustomGobo Entry;
		if (!Row->TryGetNumberField(TEXT("first"),A) || !Row->TryGetNumberField(TEXT("last"),B) ||
			!(A>=0 && B>=A && B<=255) || int32(A)!=A || int32(B)!=B ||
			!Row->TryGetStringField(TEXT("name"),Entry.Name) || !Row->TryGetStringField(TEXT("svg"),Entry.SVG)) return false;
		Entry.First=int32(A); Entry.Last=int32(B);
		const int32 Count=Staged.Num();
		if (!Replace(Staged,Entry,Error)) return false;
		if (Staged.Num()==Count) { Error=TEXT("Duplicate DMX range in fixture file."); return false; }
	}
	Out=MoveTemp(Staged);
	Error.Reset();
	return true;
}
