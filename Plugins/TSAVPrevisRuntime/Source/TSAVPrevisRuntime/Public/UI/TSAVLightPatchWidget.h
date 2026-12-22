// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVLightPatchWidget.generated.h"

class UTSAVMainWidget;
class UTSAVDMXFixtureCatalog;
namespace TSAVPatchUI { class SEditor; }

/** The patch editor has its own tab. Console and room selections stay independent. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVLightPatchWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<UTSAVMainWidget> Host;
	void UseConsoleSelection();
#if !UE_BUILD_SHIPPING
	bool Review();
#endif
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
private:
	TSharedPtr<TSAVPatchUI::SEditor> Editor;
	UPROPERTY(Transient) TObjectPtr<UTSAVDMXFixtureCatalog> Catalog;
};
