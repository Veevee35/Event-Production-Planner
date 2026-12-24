// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class SWidget;
struct FTSAVBlockingBindings;
struct FTSAVViewerPreferences;

namespace TSAVBindingRows
{
	TSharedRef<SWidget> Build(FTSAVBlockingBindings& Draft);
	TSharedRef<SWidget> BuildViewer(FTSAVViewerPreferences& Draft);
}
