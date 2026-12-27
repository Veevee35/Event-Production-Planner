// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Lighting/TSAVLightingShow.h"
#include "Project/TSAVProjectSubsystem.h"
#include "TSAVVideoSwitcher.h"

namespace TSAVLiveSnapshot
{
    // Read the existing simulator only. Never create a show, route a source,
    // or send a media URL, file path or frame to the shared timeline.
    inline void Read(UWorld* World, const TSharedRef<FJsonObject>& Out)
    {
        if (!World || !World->GetGameInstance()) return;
        const auto* Doc = World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
        if (!Doc) return;
        Out->SetStringField(TEXT("project"), Doc->GetProjectId().ToString());
        TArray<TSharedPtr<FJsonValue>> Video, Lighting;
        int32 Index = 0;
        for (TActorIterator<ATSAVVideoSwitcher> It(World); It; ++It)
        {
            ++Index;
            for (const auto& Bus : It->Buses)
            {
                const auto* Input = It->Inputs.FindByPredicate([&Bus](const FTSAVVideoInput& Item) {
                    return Item.InputId == Bus.SelectedInputId;
                });
                const FString Label = Input ? Input->Label.ToString() : TEXT("No source");
                const FString Entry = FString::Printf(TEXT("Switcher %d %s = %s"), Index,
                    *Bus.Name.ToString(), *Label);
                Video.Add(MakeShared<FJsonValueString>(Entry));
            }
        }
        if (const auto* Show = ATSAVLightingShow::Find(World, false))
        {
            Lighting.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("Master %.1f%%, blackout %s, blind %s"),
                Show->GetMaster()*100.f, Show->IsBlackout()?TEXT("on"):TEXT("off"),
                Show->IsBlind()?TEXT("on"):TEXT("off"))));
            for (int32 Stack = 0; Stack < Show->GetStackCount(); ++Stack)
            {
                const FString Entry = FString::Printf(TEXT("%s = cue %d%s"), *Show->GetStackName(Stack),
                    Show->GetStackCue(Stack), Show->IsStackPaused(Stack)?TEXT(" (paused)"):TEXT(""));
                Lighting.Add(MakeShared<FJsonValueString>(Entry));
            }
        }
        Out->SetArrayField(TEXT("video"), Video);
        Out->SetArrayField(TEXT("lighting"), Lighting);
    }
}
