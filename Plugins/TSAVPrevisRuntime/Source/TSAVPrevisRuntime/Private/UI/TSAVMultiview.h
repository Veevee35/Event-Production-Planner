// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class APlayerController;
class ATSAVVideoSwitcher;
class STSAVMultiviewGrid;
struct FTSAVVideoInput;

namespace TSAVMultiview
{
	// Both the tiles and the controller follow the saved layout, including
	// cameras added after the operator arranged the grid.
	TArray<const FTSAVVideoInput*> OrderedInputs(const ATSAVVideoSwitcher& Router);
}

/** Camera-only multiview. Selection and layout edits never change a switcher bus. */
class STSAVMultiview final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STSAVMultiview) {}
		SLATE_ARGUMENT(ATSAVVideoSwitcher*, Router)
		SLATE_ARGUMENT(APlayerController*, Owner)
		SLATE_ATTRIBUTE(FGuid, Selected)
		SLATE_ATTRIBUTE(FGuid, Secondary)
		SLATE_ATTRIBUTE(bool, Controlling)
		SLATE_ATTRIBUTE(bool, Recording)
		SLATE_ARGUMENT(TFunction<void(FGuid)>, OnSelect)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	void ReleaseFeeds();

private:
	TSharedPtr<STSAVMultiviewGrid> Grid;
};
