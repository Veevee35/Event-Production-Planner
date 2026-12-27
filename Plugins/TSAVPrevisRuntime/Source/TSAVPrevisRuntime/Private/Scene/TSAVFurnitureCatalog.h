// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Scene/TSAVEventBuilder.h"
#include "Scene/TSAVFurniture.h"

namespace TSAVFurnish
{
	using EType=ETSAVFurnitureType;
	struct FItem
	{
		TSAVFurniture::EModel Model;
		const TCHAR* Name;
		const TCHAR* Stock;
		double Width, Depth, Height, Pitch, Row;
	};

	// Standard rental sizes in cm. The grid pitch includes circulation space.
	using EModel=TSAVFurniture::EModel;
	inline constexpr FItem Items[]={
		{EModel::Chair,    TEXT("Chair"),          TEXT("seat"),     47,  54,  90,      56, 96},
		{EModel::Cocktail, TEXT("Cocktail round"), TEXT("cocktail"), 76.2,76.2,106.68, 230,230},
		{EModel::Sofa,     TEXT("Couch"),          TEXT("sofa"),     210, 90,  84,     250,220},
		{EModel::Coffee,   TEXT("Coffee table"),   TEXT("coffee"),   120, 60,  42,     180,150},
		{EModel::Lounge,   TEXT("Lounge chair"),   TEXT("lounge"),    90, 86,  84,     115,180},
		{EModel::Stool,    TEXT("Bar stool"),      TEXT("stool"),     42, 42,  76.2,    65, 95},
		{EModel::Round,    TEXT("Round table"),    TEXT("round"),    160,160,  75.5,   335,335},
		{EModel::Communal, TEXT("Banquet table"),  TEXT("banquet"),  244, 91,  75.5,   310,270}
	};
	inline const FItem& Item(EType Type) { return Items[int32(Type)]; }

	inline bool Valid(const FTSAVEventPieceSettings& Spec)
	{
		if (int32(Spec.FurnitureType)>=int32(UE_ARRAY_COUNT(Items)) || Spec.Contacts.Num()!=Spec.Count ||
			Spec.Width>2000 || Spec.Depth>2000 || Spec.Height>1000) return false;
		for (const auto& Point : Spec.Contacts)
			if (Point.ContainsNaN() || Point.GetAbsMax()>200000) return false;
		return true;
	}
}
