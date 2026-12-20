// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class SWidget;
class UWorld;

namespace TSAVHousePanel
{
	// The compact version drives all zones from the fixture attributes column.
	TSharedRef<SWidget> Make(UWorld* World,bool bAllZones=false);
}
