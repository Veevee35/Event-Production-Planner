// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVProjectBrowserWidget.generated.h"

enum class ETSAVProjectAction : uint8 { Browse, Save, SaveAs, New, Quit };

/** Named saves, previous versions and unsaved-change protection in the standalone app. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVProjectBrowserWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	static void Open(APlayerController* Player, ETSAVProjectAction Action = ETSAVProjectAction::Browse,
		FSimpleDelegate OnComplete = FSimpleDelegate());
	static bool IsOpen(const APlayerController* Player);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	static void ShowReceipt(APlayerController* Player, const FString& Message);
	FString Receipt;
	ETSAVProjectAction InitialAction = ETSAVProjectAction::Browse;
	FSimpleDelegate OnFinished;
};
