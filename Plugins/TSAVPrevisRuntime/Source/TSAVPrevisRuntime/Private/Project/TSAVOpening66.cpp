// Copyright TSAV. All Rights Reserved.
#include "Project/TSAVOpening66.h"
#include "UI/TSAVLightGuide67.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Scene/TSAVEventBuilder.h"
#include "Timeline/TSAVTimeline.h"
#include "Timeline/TSAVTimelineAudio.h"
#include "Lighting/TSAVLightingShow.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVViewerPreferences.h"
#include "Video/TSAVCameraActor.h"
#include "Video/TSAVScreens66.h"
#include "TSAVDMXFixture.h"
#include "TSAVOutputPolicy.h"
#include "TSAVLEDWall.h"
#include "TSAVVideoSwitcher.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"

namespace TSAVOpening66
{
    // Keep a stable identity across project saves, renaming and installation upgrades.
    static const FGuid WalkOnId(0x1d997cdb,0x65264f01,0x987a764d,0xb8f34260);
    static const FGuid HostId(0xa0e32eff,0x86134328,0x88a7e111,0x17e595ea);

    static FString MusicPath()
    {
        FString Path=FPaths::ConvertRelativePathToFull(FString(FPlatformProcess::BaseDir())/TEXT("../../../ShowPlanner/WalkOn67.wav"));
        FPaths::CollapseRelativeDirectories(Path);
        return Path;
    }

    void Relink(FTSAVTimelineData& Data)
    {
        for (auto& Cue : Data.Cues)
        {
            if (Cue.Id!=WalkOnId || Cue.Type!=ETSAVCueType::Audio) continue;
            FString Original=Cue.Path;
            FPaths::NormalizeFilename(Original);
            const bool Legacy=Original.EndsWith(TEXT("/ShowPlanner/WalkOn66.wav"));
            if (!Legacy && !Original.EndsWith(TEXT("/ShowPlanner/WalkOn67.wav"))) continue;
            const FString Local=Legacy ? FPaths::GetPath(MusicPath())/TEXT("WalkOn66.wav") : MusicPath();
            if (FPaths::FileExists(Local)) Cue.Path=Local;
        }
    }

    static bool Fail(FString& Message,const FString& Reason)
    {
        Message=Reason;
        return false;
    }

    static UTSAVTimeline* Transport(UWorld* World)
    {
        return World ? World->GetSubsystem<UTSAVTimeline>() : nullptr;
    }

    static ATSAVVideoSwitcher* Switcher(UWorld* World,FGuid Id={})
    {
        for (TActorIterator<ATSAVVideoSwitcher> It(World); It; ++It)
            if (!Id.IsValid() || It->SwitcherId==Id) return *It;
        return nullptr;
    }

    bool IsOpening(UWorld* World)
    {
        auto* TL=Transport(World);
        return TL && TL->GetData().Performers.ContainsByPredicate([](const auto& P){return P.Id==HostId;});
    }

    double Position(UWorld* World)
    {
        auto* TL=Transport(World);
        return TL ? TL->Position() : 0.;
    }

    bool Playing(UWorld* World)
    {
        auto* TL=Transport(World);
        return TL && TL->Playing();
    }

    void View(UWorld* World,int32 Index)
    {
        auto* PC=World ? Cast<ATSAVPlayerController>(World->GetFirstPlayerController()) : nullptr;
        if (!PC || !IsOpening(World)) return;
        FTSAVEventOptions Options;
        FTSAVEventLayout L;
        FString Error;
        bool Inferred=false;
        if (!FTSAVEventBuilder::Read(World,Options,Inferred) || !FTSAVEventBuilder::Plan(Options,L,Error)) return;
        FVector Eye=L.ViewLocation;
        FVector Aim=L.ViewTarget;
        if (Index==1)
        {
            // Fit both screen edges between the tools and the right-hand guide.
            // The editor lens maintains horizontal FOV, even on ultrawide displays.
            int32 Width=0,Height=0;
            PC->GetViewportSize(Width,Height);
            const double Pixels=FMath::Max(960,Width);
            const double Scale=UWidgetLayoutLibrary::GetViewportScale(World);
            const double Lens=FMath::Tan(FMath::DegreesToRadians(double(FTSAVViewerPreferences::Get().Fov)*.5));
            const double LeftPad=FMath::Clamp(FMath::Max(244.,274.*Scale)/Pixels,.11,.29);
            const double RightPad=FMath::Clamp(FMath::Max(320.,370.*Scale)/Pixels,.15,.36);
            const double Left=FMath::Atan((1.-2.*LeftPad)*Lens);
            const double Right=FMath::Atan((1.-2.*RightPad)*Lens);
            const double HalfSpan=L.StageWidthCm*.5+L.WingCm+L.ScreenWidthCm;
            const double Distance=HalfSpan/FMath::Tan((Left+Right)*.5);
            Eye=FVector(-Distance,0,218);
            Aim=FVector(0,Distance*FMath::Tan((Left-Right)*.5),L.StageHeightCm+144);
        }
        else if (Index==2)
        {
            Aim=FVector(-L.StageDepthCm*.22+38,0,L.StageHeightCm+111);
            Eye=Aim+FVector(-275,-60,34);
        }
        else if (Index==3)
        {
            Aim=FVector(L.StageDepthCm*.5+L.UpstageCm-L.RoomDepthCm*.5,0,0);
            Eye=Aim+FVector(-L.RoomDepthCm*.15,0,FMath::Max(L.RoomDepthCm*1.05f,L.RoomWidthCm*.65f));
        }
        PC->ViewFrom(Eye,Aim);
    }

    static void HostTrack(FTSAVTimelineData& Data,const FTSAVEventLayout& L)
    {
        auto& Host=Data.Performers.AddDefaulted_GetRef();
        Host.Id=HostId;
        Host.Name=TEXT("Host");
        Host.ActiveTake=TEXT("Wing to lectern");
        Host.ColorIndex=1;
        Host.bOffstageBeforeFirst=true;
        const double Wing=L.BackdropBounds.Min.Y;
        const double Behind=L.BackdropBounds.Max.X+53;
        const double Mark=-L.StageDepthCm*.22+49;
        const double Deck=L.StageHeightCm;
        Host.Home=FVector(Behind,Wing+64,Deck);
        Host.Yaw=-90;
        // Stride is cumulative distance. Pause with weight on both feet, then
        // turn behind the microphone, never passing through the lectern.
        auto Key=[&](double At,double X,double Y,double Face,double Weight)
        {
            const FVector Point(X,Y,Deck);
            double Distance=0;
            if (!Host.Keys.IsEmpty())
                Distance=Host.Keys.Last().Stride+FVector::Dist(Point,Host.Keys.Last().Feet);
            auto& K=Host.Keys.AddDefaulted_GetRef();
            K.Seconds=At; K.Feet=Point; K.Yaw=Face; K.Weight=Weight; K.Stride=Distance;
        };
        Key(4,Behind,Wing+64,-90,0);
        Key(4.50,Behind,Wing+28,-90,.88);
        Key(5.15,Behind-4,Wing-52,-105,.96);
        Key(5.65,214,Wing-92,-152,.95);
        Key(6.15,152,Wing-92,163,.96);
        Key(7.45,12,-401,143,.97);
        Key(8.95,-145,-284,149,.92);
        Key(9.55,-183,-264,180,0);
        Key(10.6,-183,-264,180,0);
        Key(11.25,-174,-251,45,.53);
        Key(12.6,Mark+18,-167,50,.94);
        Key(13.9,Mark+24,-65,101,.82);
        Key(14.75,Mark+14,-12,130,.52);
        Key(15.35,Mark,0,180,0);
        Key(16,Mark,0,180,0);
        Key(20,Mark,0,180,0);
    }

    static bool StoreLook(UWorld* World,ATSAVLightingShow* Show,int32 Number,int32 Palette)
    {
        const FLinearColor Colors[]={{.15f,.065f,1},{1,.29f,.035f},{.018f,.88f,.61f}};
        const FLinearColor Accent=Colors[FMath::Clamp(Palette,0,2)];
        TArray<ATSAVDMXFixture*> Front,Center,Rear,House;
        for (TActorIterator<ATSAVDMXFixture> It(World); It; ++It)
        {
            if (It->IsShowAccessory()) continue;
            const FVector At=It->GetActorLocation();
            if (At.Z<140) House.Add(*It);
            else if (At.X>0) Rear.Add(*It);
            else if (FMath::Abs(At.Y)<125) Center.Add(*It);
            else Front.Add(*It);
        }
        if (Center.IsEmpty() || Front.IsEmpty() || Rear.IsEmpty()) return false;

        auto Tint=[Show](const TArray<ATSAVDMXFixture*>& Lights,const FLinearColor& Color,float Level)
        {
            if (!Lights.IsEmpty()) Show->SetProgrammer(Lights,{{TEXT("Dimmer"),Level},
                {TEXT("Red"),Color.R},{TEXT("Green"),Color.G},{TEXT("Blue"),Color.B}});
        };
        const FLinearColor Key(1,.83f,.66f);
        const FLinearColor Blue(.045f,.29f,1);
        const TCHAR* Label=TEXT("Doors open");
        if (Number==1)
        {
            Tint(Front,Accent,.048f);
            Tint(Center,Accent,.035f);
            Tint(Rear,Accent,.16f);
            Tint(House,Accent,.39f);
        }
        else if (Number==2)
        {
            // Adjacent spot fields overlap at head height. Leave headroom for
            // the warm jacket, skin and the lectern in both camera feeds.
            Tint(Front,Key,.047f);
            Tint(Center,Key,.052f);
            Tint(Rear,FLinearColor(.02f,.7f,1),.14f);
            Tint(House,Blue,.13f);
            Label=TEXT("Walk-on chase");
        }
        else
        {
            Tint(Front,Key,.02f);
            Tint(Center,Key,.064f);
            Tint(Rear,Blue,.083f);
            Tint(House,Blue,.08f);
            Label=TEXT("Speaker special");
        }
        const bool Saved=Show->CaptureScene(Number,Label,Number==1 ? 0.f : Number==2 ? .65f : .45f);
        Show->ClearProgrammer();
        return Saved && (Number!=2 || TSAVLightGuide67::Install(Show));
    }

    static bool ReadyToEdit(UWorld* World,UTSAVTimeline* TL,FString& Message)
    {
        auto* GI=World ? World->GetGameInstance() : nullptr;
        auto* Commands=GI ? GI->GetSubsystem<UTSAVCommandSubsystem>() : nullptr;
        if (!TL || !Commands || !GI->GetSubsystem<UTSAVProjectSubsystem>())
            return Fail(Message,TEXT("Wait for the event workspace to open."));
        if (Commands->ShowLocked() || Commands->EditingTransform())
            return Fail(Message,TEXT("Unlock the show and finish the active edit before continuing."));
        if (TL->Chase() || TL->RecordingMovement() || TL->RecordingCamera() || TL->ControlledId().IsValid())
            return Fail(Message,TEXT("Finish recording or character control and turn off timecode chase first."));
        // Do not interrupt a live production or silently disarm a crew member's devices.
        auto* Policy=UTSAVOutputPolicy::Find(World);
        if (!Policy) return Fail(Message,TEXT("The private rehearsal controls are unavailable."));
        if (TL->Armed(true) || TL->Armed(false))
            return Fail(Message,TEXT("Disarm MIDI input and output in Timeline before starting this rehearsal."));
        if (auto* Art=World->GetSubsystem<UTSAVArtNetOutput>(); Art && Art->Sending())
            return Fail(Message,TEXT("Stop Art-Net output before starting this rehearsal."));
        for (TActorIterator<ATSAVLightingShow> It(World); It; ++It)
            if (It->bNetworkOutput) return Fail(Message,TEXT("Turn off DMX output before starting this rehearsal."));
        for (TActorIterator<ATSAVVideoSwitcher> It(World); It; ++It)
            if (It->IsNDIProgramActive()) return Fail(Message,TEXT("Stop NDI Program before starting this rehearsal."));
        if (!Policy->Locked(ETSAVOutput::Visca))
            for (TActorIterator<ATSAVCameraActor> It(World); It; ++It)
                if (It->bEnableViscaOverIp) return Fail(Message,TEXT("Turn off VISCA or lock PTZ in Outputs before starting this rehearsal."));
        return true;
    }

    static bool Program(UWorld* World,const FTSAVEventLayout& Layout,FTSAVTimelineData& Data,
        TArray<AActor*>& Added,FString& Message)
    {
        auto* Router=Switcher(World);
        if (!Router) return Fail(Message,TEXT("The video switcher could not be created."));
        const FGuid Inputs[]={Router->EnsureBackdropInput(),Router->GetBusInputId(TEXT("Program")),Router->GetBusInputId(TEXT("Preview"))};
        for (AActor* Actor : Added)
        {
            auto* Camera=Cast<ATSAVCameraActor>(Actor);
            if (!Camera) continue;
            const bool Close=Router->Inputs.ContainsByPredicate([&](const FTSAVVideoInput& Source)
                {return Source.InputId==Inputs[2] && Source.ProviderId==Camera->CameraId;});
            if (Close)
            {
                // Keep headroom while cropping the audience out of the speaking shot.
                const FVector Subject=Layout.CameraTarget(1)+FVector(49,0,21);
                Camera->TiltDegrees=(Subject-Camera->GetActorLocation()).Rotation().Pitch;
                Camera->SetLens(Camera->FocalLengthMm*1.23f,Camera->Aperture,Camera->FocusDistanceCm+49.f);
            }
            Camera->ApplyImageControls(Camera->Aperture,Camera->FocusDistanceCm,Close ? 1.5f : 3.f,false);
        }
        auto* Show=ATSAVLightingShow::Find(World,true);
        if (!Show) return Fail(Message,TEXT("The lighting console could not be created."));
        Added.AddUnique(Show);

        const double Times[]={0.,4.,16.};
        const TCHAR* Shots[]={TEXT("Opening graphic"),TEXT("CAM 1 / Wide"),TEXT("CAM 2 / Lectern")};
        for (int32 I=0; I<3; ++I)
        {
            if (!StoreLook(World,Show,I+1,0))
                return Fail(Message,FString::Printf(TEXT("Could not store lighting scene %d."),I+1));
            const auto& Scene=Show->GetData().Cues.Last();
            auto& LX=Data.Cues.AddDefaulted_GetRef();
            LX.Type=ETSAVCueType::Lighting;
            LX.Name=Scene.Name;
            LX.Seconds=Times[I];
            LX.StackId=Show->GetData().StackId;
            LX.SceneId=Scene.SceneId;
            LX.Duration=Scene.FadeSeconds;

            auto& Video=Data.Cues.AddDefaulted_GetRef();
            Video.Type=ETSAVCueType::Video;
            Video.Name=Shots[I];
            Video.Seconds=Times[I];
            Video.SwitcherId=Router->SwitcherId;
            Video.InputId=Inputs[I];
            Video.Action=TEXT("Program");
            if (I==1)
            {
                auto& Music=Data.Cues.AddDefaulted_GetRef();
                Music.Id=WalkOnId;
                Music.Type=ETSAVCueType::Audio;
                Music.Path=MusicPath();
                Music.Name=TEXT("Host walk-on");
                Music.Seconds=Times[I];
                Music.Duration=Times[2]-Times[1];
                Music.Volume=.96f;
            }
        }
        HostTrack(Data,Layout);
        const auto& First=Data.Cues[0];
        if (!Data.Validate() || !Router->SetBusInput(TEXT("Program"),Inputs[0]) ||
            !Show->TimelineGo(First.StackId,First.SceneId,0.f))
            return Fail(Message,TEXT("Could not cue the pre-show look. Check the lights and screen routes."));
        return true;
    }

    static bool MusicReady(const FString& Path,FString& Message)
    {
        double Duration=0;
        FString Why;
        if (!FTSAVTimelineAudio::Probe(Path,Duration,Why))
            return Fail(Message,TEXT("Could not open the walk-on music. ")+Why);
        if (!FMath::IsNearlyEqual(Duration,12.,.035))
            return Fail(Message,TEXT("The walk-on music must be 12 seconds long."));
        return true;
    }

    bool CanBuild(UWorld* World,FString& Message)
    {
        Message.Reset();
        auto* TL=Transport(World);
        if (!ReadyToEdit(World,TL,Message)) return false;
        const auto& Old=TL->GetData();
        const auto* Doc=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
        const TCHAR* Existing=TEXT("Save this show, then start a new project for the guided opening.");
        if (!Old.Cues.IsEmpty() || !Old.Performers.IsEmpty() || !Old.Props.IsEmpty() ||
            !Old.CameraTracks.IsEmpty() || !Old.Bindings.IsEmpty() || TL->Playing() ||
            !Doc->EventSetup.IsEmpty() || !Doc->GetCurrentProjectPath().IsEmpty() ||
            (Doc->IsDirty() && Doc->PlanJson!=TEXT("{}"))) return Fail(Message,Existing);
        for (TActorIterator<AActor> It(World); It; ++It)
            if (It->FindComponentByClass<UTSAVSceneObjectComponent>()) return Fail(Message,Existing);
        return true;
    }

    void Defaults(FTSAVEventOptions& O)
    {
        O=FTSAVEventOptions();
        O.Preset=ETSAVEventPreset::Conference;
        O.Guests=500;
        O.bAdvanced=O.bSeatedGuests=true;
        O.Seating.bCustom=true;
        O.Seating.MaxAcross=10;
        O.Seating.RowsPerBlock=10;
        O.Seating.AisleWidthCm=152.4f;
        O.StageWidthCm=1219.2f;
        O.StageDepthCm=609.6f;
        O.bDrape=true;
        O.Video.Cameras=2;
        O.Backdrop.bEnabled=true;
        O.Backdrop.Output=TEXT("Aux 1");
        O.Backdrop.EmissiveStrength=1.8f;
        O.Backdrop.SetbackCm=106.f; // Leave a concealed walk-on lane behind the wall.
        O.Backdrop.Resize(16,8);
        O.Rig.Front=7;
        O.Rig.Rear=6;
        O.Rig.bPerimeter=true;
        O.Rig.UplightCount=16;
    }

    bool BuildGuided(UWorld* World,const FTSAVEventOptions& O,FString& Message)
    {
        if (!CanBuild(World,Message)) return false;
        if (!MusicReady(MusicPath(),Message)) return false;
        auto* TL=Transport(World);
        const auto& Old=TL->GetData();

        // The host path is authored relative to the deck, its concealed
        // entrance lane and a centered lectern. Validate before the undo batch.
        if (!O.bAdvanced || O.Preset!=ETSAVEventPreset::Conference || O.Guests!=500 || O.Format!=0 ||
            O.Seating.bManual || !O.bSeatedGuests)
            return Fail(Message,TEXT("Choose Advanced Start, Conference and 500 seated theatre guests."));
        if (!FMath::IsNearlyEqual(O.StageWidthCm,1219.2f,1.f) || !FMath::IsNearlyEqual(O.StageDepthCm,609.6f,1.f) ||
            !O.StageImport.Empty() || !O.RoomImport.Empty())
            return Fail(Message,TEXT("Use the 40 x 20 ft stage in the generated room for the host's walk."));
        const auto& B=O.Backdrop;
        if (!B.bEnabled || !B.OnDeck() || B.Columns!=16 || B.Rows!=8 || B.Output!=TEXT("Aux 1") ||
            !FMath::IsNearlyEqual(B.SetbackCm,106.f,1.f) || !FMath::IsNearlyEqual(B.PanelWidthCm,50.f,.1f))
            return Fail(Message,TEXT("Use a 16 x 8 LED backdrop on the stage, 50 cm cabinets, 106 cm inset and Aux 1."));
        if (!O.bVideo || O.Video.bProjection || O.Video.Placement!=ETSAVWallPlacement::Both || O.Video.Cameras!=2)
            return Fail(Message,TEXT("Use two cameras and LED walls on both sides for the switcher lesson."));
        if (!O.bLighting || !O.bAudio || O.Rig.Front!=7 || O.Rig.Rear!=6 || !O.Rig.bPerimeter || O.Rig.UplightCount!=16)
            return Fail(Message,TEXT("Enable audio and lighting with 7 front, 6 rear and 16 perimeter lights."));
        FTSAVEventLayout Layout;
        FTSAVTimelineData Data=Old;

        // The console and all three scene IDs enter the same undo batch as
        // the physical room. The transport is committed only after cabling succeeds.
        auto Setup=[&](TArray<AActor*>& Added,TFunction<void(bool)>& Toggle)
        {
            if (!Program(World,Layout,Data,Added,Message)) return false;
            Toggle=[Ref=TWeakObjectPtr<UTSAVTimeline>(TL),Before=Old,After=Data](bool Forward)
            {
                if (!Ref.IsValid()) return;
                Ref->Restore(Forward ? After : Before);
            };
            return true;
        };
        UTSAVOutputPolicy::Find(World)->LockAll();
        if (!FTSAVEventBuilder::Build(World,O,Layout,Message,Setup)) return false;
        TL->Restore(MoveTemp(Data));
        auto* Doc=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
        Doc->SetProjectName(TEXT("Corporate opening - 500"));
        Doc->MarkDirty();
        View(World,0);
        Message=TEXT("500 seats, three looks and a 20-second opening are ready to rehearse.");
        return true;
    }

    bool Recall(UWorld* World,double Seconds,bool bPlay,FString& Message)
    {
        auto* TL=Transport(World);
        if (!ReadyToEdit(World,TL,Message)) return false;
        if (!IsOpening(World)) return Fail(Message,TEXT("Create or open the guided event first."));
        if (!FMath::IsFinite(Seconds)) return Fail(Message,TEXT("Choose a valid time."));
        auto* Show=ATSAVLightingShow::Find(World);
        if (!Show || Show->IsBlind() || Show->IsRecording())
            return Fail(Message,TEXT("Return to the live lighting console and finish any recording first."));

        UTSAVOutputPolicy::Find(World)->LockAll();
        TSAVScreens66::Restore(World);
        TL->Pause();
        TL->Seek(FMath::Clamp(Seconds,0.,20.));
        if (bPlay)
        {
            View(World,1);
            TL->Play();
            if (!TL->Playing()) return Fail(Message,TEXT("Check the show timeline before playing."));
            Message=TEXT("Playing the opening.");
            return true;
        }
        // A static teaching mark shows the completed look, even at the exact
        // beginning of its fade. Avoid starting music or sending MIDI on seek.
        const FTSAVTimelineCue *LX=nullptr,*Video=nullptr;
        for (const auto& C : TL->GetCues())
        {
            if (C.Seconds>TL->Position()) break;
            if (C.Type==ETSAVCueType::Lighting) LX=&C;
            if (C.Type==ETSAVCueType::Video && C.Action==TEXT("Program")) Video=&C;
        }
        auto* Router=Video ? Switcher(World,Video->SwitcherId) : nullptr;
        if (!LX || !Router || !Router->SetBusInput(TEXT("Program"),Video->InputId) ||
            !Show->TimelineGo(LX->StackId,LX->SceneId,float(FMath::Max(LX->Duration,TL->Position()-LX->Seconds))))
            return Fail(Message,TEXT("Check this mark's lighting and Program cues in the timeline."));
        Message=LX->Name+TEXT("  /  ")+Video->Name;
        return true;
    }

    bool SetPalette(UWorld* World,int32 Index,FString& Message)
    {
        if (Index<0 || Index>2) return Fail(Message,TEXT("Choose indigo, amber or teal."));
        if (!Recall(World,0,false,Message)) return false;
        auto* Show=ATSAVLightingShow::Find(World);
        const auto& Book=Show->GetData();
        const auto* First=Book.Cues.FindByPredicate([](const auto& C){return C.Number==1 && C.bScene;});
        if (!First || !Transport(World)->GetCues().ContainsByPredicate([&](const auto& C)
                {return C.Type==ETSAVCueType::Lighting && C.Seconds==0 && C.StackId==Book.StackId && C.SceneId==First->SceneId;}))
            return Fail(Message,TEXT("Select the original lighting stack with Doors open in scene 1."));
        const bool WasEditing=Show->IsSceneEditMode();
        Show->SetSceneEditMode(true);
        const bool Saved=StoreLook(World,Show,1,Index);
        Show->SetSceneEditMode(WasEditing);
        if (!Saved) return Fail(Message,TEXT("Could not update scene 1. Check the stage lighting rig."));
        World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>()->MarkDirty();
        if (!Recall(World,0,false,Message)) return false;
        const TCHAR* Names[]={TEXT("Indigo"),TEXT("Amber"),TEXT("Teal")};
        Message=FString(Names[Index])+TEXT(" saved to the pre-show lighting scene.");
        return true;
    }

    bool Check(UWorld* World,FString& Message)
    {
        auto* TL=Transport(World);
        if (!TL || !IsOpening(World) || !TL->GetData().Validate())
            return Fail(Message,TEXT("The opening timeline or host track is missing."));
        int32 Seats=0, Walls=0;
        ATSAVEventScenery* Lectern=nullptr;
        for (TActorIterator<ATSAVEventScenery> It(World); It; ++It)
        {
            const auto& S=It->GetSettings();
            if (S.Kind==ETSAVEventPiece::Seats) Seats+=S.Count;
            if (S.Kind==ETSAVEventPiece::Lectern) Lectern=*It;
        }
        for (TActorIterator<ATSAVLEDWall> It(World); It; ++It)
            if (!It->PanelLinks.IsEmpty()) ++Walls;
        if (Seats!=500 || Walls<3 || !Lectern)
            return Fail(Message,FString::Printf(TEXT("Check the room. Found %d seats, %d LED walls and %d lectern."),Seats,Walls,Lectern ? 1 : 0));

        const auto& Data=TL->GetData();
        const auto* Track=Data.Performers.FindByPredicate([](const auto& P){return P.Id==HostId;});
        FVector Feet;
        if (!Track || !Track->bOffstageBeforeFirst || Track->Keys.Num()<3 || !TL->BlockingPosition(HostId,Feet))
            return Fail(Message,TEXT("Check the host's entrance and movement take."));
        const auto& Last=Track->Keys.Last();
        if (Track->Keys[0].Seconds!=4. || Last.Seconds<16. || Last.Weight!=0. ||
            !Last.Feet.Equals(Lectern->GetActorLocation()+FVector(49,0,0),2.) ||
            FVector::Dist2D(Track->Keys[0].Feet,Last.Feet)<400 ||
            (TL->Position()>=16. && !Feet.Equals(Last.Feet,2.)))
            return Fail(Message,TEXT("Check the path from the wing to the speaking mark behind the microphone."));

        const auto* Walk=TL->FindCue(WalkOnId);
        if (!Walk || Walk->Type!=ETSAVCueType::Audio || Walk->Seconds!=4. || Walk->Duration!=12.)
            return Fail(Message,TEXT("Check the 12-second walk-on audio cue at 4 seconds."));
        if (!MusicReady(Walk->Path,Message)) return false;

        const auto Scenes=TL->LightingChoices();
        const auto Routes=TL->VideoChoices();
        TSet<FGuid> SeenScenes,SeenInputs;
        for (const double Time : {0.,4.,16.})
        {
            const auto* LX=Data.Cues.FindByPredicate([Time](const auto& C){return C.Type==ETSAVCueType::Lighting && C.Seconds==Time;});
            const auto* V=Data.Cues.FindByPredicate([Time](const auto& C){return C.Type==ETSAVCueType::Video && C.Seconds==Time && C.Action==TEXT("Program");});
            if (!LX || !Scenes.ContainsByPredicate([&](const auto& C){return C.SceneId==LX->SceneId && C.StackId==LX->StackId;}))
                return Fail(Message,FString::Printf(TEXT("Check the lighting scene at %.0f seconds."),Time));
            if (!V || !Routes.ContainsByPredicate([&](const auto& C){return C.InputId==V->InputId && C.SwitcherId==V->SwitcherId;}))
                return Fail(Message,FString::Printf(TEXT("Check the Program source at %.0f seconds."),Time));
            SeenScenes.Add(LX->SceneId);
            SeenInputs.Add(V->InputId);
        }
        if (SeenScenes.Num()!=3 || SeenInputs.Num()!=3)
            return Fail(Message,TEXT("The opening needs three distinct lighting looks and video sources."));
        Message=TEXT("500 seats, lectern, host path, three lighting looks, three screen routes and walk-on audio checked.");
        return true;
    }
}
