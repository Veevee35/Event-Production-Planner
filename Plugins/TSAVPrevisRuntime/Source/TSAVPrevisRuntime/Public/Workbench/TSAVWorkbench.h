// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "UI/TSAVMenuButton.h"

class AActor;
class APlayerController;
class UWidget;
class UUserWidget;

/** Modeless workbench and its detachable tabs. Open tabs and the current
 * selection are independent, so picking something new never loses an edit target. */
class TSAVPREVISRUNTIME_API FTSAVWorkbench
{
public:
    void Init(APlayerController* Player, TFunction<void(ETSAVMenuAction)> Action);
    void SetDetails(UWidget* Content);
    void Inspect(AActor* Actor);
    void Quick();
    bool OpenTool(UUserWidget* Widget);
    bool Panel(UWidget* Content,const FString& Title);
    // Slate pages retain their live widget when transferred. A close callback can
    // finish saving before explicitly calling RemovePage.
    bool OpenPage(FName Key, const FString& Title, TSharedRef<class SWidget> Content,
        TFunction<void()> OnClose, bool bNewWindow=false, TOptional<FVector2D> DropPoint={});
    bool HasPage(FName Key) const;
    bool FocusPage(FName Key);
    void RemovePage(FName Key);
    void CloseTool(const UWidget* Widget = nullptr);
    void ResetTabs();
    int32 Layout65(bool Save,TFunction<void(FString)> Reopen);
    bool HasTool(const UWidget* Widget = nullptr) const;
#if !UE_BUILD_SHIPPING
    void TestAction(ETSAVMenuAction Action);
    int32 TabCount() const;
    bool SelectTab(AActor* Actor);
    void RemoveTab(AActor* Actor);
    bool TestTear();
    bool TestReturn();
    bool TestWindows(int32 Step);
    bool TestGroups(int32 Step);
    bool Capture(const FString& File,bool Floating=false) const;
#endif
private:
    TSharedPtr<struct FTSAVWorkbenchImpl> Impl;
};
