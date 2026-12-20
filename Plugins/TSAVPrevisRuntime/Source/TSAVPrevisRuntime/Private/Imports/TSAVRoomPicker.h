// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class SWidget;
struct FTSAVModelSpec;

namespace TSAVRoomPicker
{
    /** Edit a temporary envelope. Only Apply changes the import draft. */
    bool Open(const TSharedRef<SWidget>& Parent,FTSAVModelSpec& Spec);
    TSharedRef<SWidget> CreatePicker(const FTSAVModelSpec& Spec);
#if !UE_BUILD_SHIPPING
    bool Review(const TSharedRef<SWidget>& Picker,FTSAVModelSpec& Spec,const FBox& DesiredBoundsCm);
#endif
}
