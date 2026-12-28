// Copyright TSAV. All Rights Reserved.
#include "Project/TSAVPlanningSubsystem.h"
#include "TSAVHistory.h"
#include "TSAVTeam.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Framework/Application/SlateApplication.h"
#include "SWebBrowser.h"
#include "WebBrowserModule.h"
#include "Widgets/SWindow.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMutex.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace TSAVSchedule
{
    using FObject = TSharedPtr<FJsonObject>;
    static FText Title(const FString& Page)
    {
        if(Page==TEXT("crew69"))return FText::FromString(TEXT("Crew   |   Event Production Planner"));
        if(Page==TEXT("join69"))return FText::FromString(TEXT("Join crew server   |   Event Production Planner"));
        return FText::FromString(TEXT("Event calendar and inventory   |   Event Production Planner"));
    }

    static bool Reviewing()
    {
#if !UE_BUILD_SHIPPING
        return FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVScheduleQA"));
#else
        return false;
#endif
    }
    static FString Directory()
    {
        // Exercise the real file bridge in a separate, synthetic workspace.
        return Reviewing() ? FPaths::ProjectSavedDir()/TEXT("ScheduleQA") : UTSAVProjectSubsystem::GetProjectsDirectory();
    }
    static FObject Read(const FString& Text)
    {
        FObject Result;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Result)) return nullptr;
        return Result;
    }
    static FString Stamp(const FString& File)
    {
        auto& Files = IFileManager::Get();
        return LexToString(Files.GetTimeStamp(*File).GetTicks()) + TEXT("-") + LexToString(Files.FileSize(*File));
    }
    static TArray<FString> Projects()
    {
        TArray<FString> Names;
        IFileManager::Get().FindFiles(Names, *(Directory()/TEXT("*.tsav")), true, false);
        Names.Sort();
        return Names;
    }
    static void List(const TSharedRef<FJsonObject>& Out)
    {
        TArray<TSharedPtr<FJsonValue>> Files;
        for (const auto& Name : Projects())
        {
            auto Entry=MakeShared<FJsonObject>();
            Entry->SetStringField(TEXT("name"),Name);
            Entry->SetStringField(TEXT("stamp"),Stamp(Directory()/Name));
            Files.Add(MakeShared<FJsonValueObject>(Entry));
        }
        Out->SetArrayField(TEXT("projects"),Files);
    }
    // Read a single selected show without deserializing actors or changing the
    // open document. Only planning data travels to the local schedule window.
    static bool Gear(const FObject& Input,const TSharedRef<FJsonObject>& Out,int32& Code)
    {
        FString Name,Text;
        Code=400;
        if (!Input || !Input->TryGetStringField(TEXT("name"),Name) || Name!=FPaths::GetCleanFilename(Name)
            || !Projects().Contains(Name)) return false;
        const FString Path=Directory()/Name, Before=Stamp(Path);
        Code=422;
        if (IFileManager::Get().FileSize(*Path)>256*1024*1024 || !FFileHelper::LoadFileToString(Text,*Path))return false;
        const auto Root=Read(Text);
        const FObject *Scene=nullptr,*Identity=nullptr;
        const TArray<TSharedPtr<FJsonValue>>* Objects=nullptr;
        if (!Root || !Root->TryGetObjectField(TEXT("project"),Identity) || !Root->TryGetArrayField(TEXT("objects"),Objects))return false;
        Out->SetObjectField(TEXT("project"),*Identity);
        TSAVHistory::Preflight(Root,Out);
        bool CheckOnly=false;
        if (Input->TryGetBoolField(TEXT("checkOnly"),CheckOnly) && CheckOnly)
        {
            Out->SetStringField(TEXT("stamp"),Before);
            return true;
        }
        if (Root->TryGetObjectField(TEXT("inventoryScene"),Scene))
        {
            if (!(*Scene)->HasTypedField<EJson::Array>(TEXT("devices")))return false;
            Out->SetObjectField(TEXT("scene"),*Scene);
        }
        else
        {
            // Older files have no exploded assembly list. Include identifiable
            // items, but always keep a visible incomplete-inventory warning.
            TArray<TSharedPtr<FJsonValue>> Legacy;
            for (const auto& Value : *Objects)
            {
                if (!Value || Value->Type!=EJson::Object)continue;
                const auto Entry=Value->AsObject();
                FString Class,Data,Id;
                if (!Entry->TryGetStringField(TEXT("class"),Class))continue;
                auto Item=MakeShared<FJsonObject>();
                Item->SetStringField(TEXT("kind"),FPaths::GetExtension(Class));
                Entry->TryGetStringField(TEXT("id"),Id);
                Item->SetStringField(TEXT("id"),Id.Replace(TEXT("-"),TEXT("")));
                if (Class.EndsWith(TEXT(".TSAVAudioActor")) || Class.EndsWith(TEXT(".TSAVDMXFixture")) ||
                    Class.EndsWith(TEXT(".TSAVCameraActor")) || Class.EndsWith(TEXT(".TSAVEventScenery")))
                {
                    if (Entry->TryGetStringField(TEXT("customState"),Data))
                        if (auto State=Read(Data))Item->SetObjectField(TEXT("data"),State);
                }
                Legacy.Add(MakeShared<FJsonValueObject>(Item));
            }
            Out->SetArrayField(TEXT("legacy"),Legacy);
        }
        FString Plan;
        if (Root->TryGetStringField(TEXT("showPlan"),Plan) && !Plan.IsEmpty())
        {
            const auto Parsed=Read(Plan);
            if (!Parsed)return false;
            const FObject* State=nullptr;
            if (Parsed->TryGetObjectField(TEXT("state"),State))
            {
                auto Selected=MakeShared<FJsonObject>();
                for (const TCHAR* Key : {TEXT("inventory"),TEXT("power"),TEXT("cable"),TEXT("truck"),TEXT("pa"),TEXT("rigging"),TEXT("coverage"),TEXT("floor"),TEXT("engineering"),TEXT("analysis")})
                    if (const auto* Field=(*State)->Values.Find(Key)) Selected->SetField(Key,*Field);
                const FObject *Crew=nullptr,*Leads=nullptr;
                if ((*State)->TryGetObjectField(TEXT("crew"),Crew))
                {
                    auto Fields=MakeShared<FJsonObject>();
                    for (const TCHAR* Key : {TEXT("code"),TEXT("next"),TEXT("leads"),TEXT("marks"),TEXT("tasks")})
                        if (const auto* Field=(*Crew)->Values.Find(Key)) Fields->SetField(Key,*Field);
                    Selected->SetObjectField(TEXT("crew"),Fields);
                    if ((*Crew)->TryGetObjectField(TEXT("leads"),Leads)) Out->SetObjectField(TEXT("leads"),*Leads);
                }
                Out->SetObjectField(TEXT("state"),Selected);
            }
        }
        if (Stamp(Path)!=Before){Code=409;return false;}
        Out->SetStringField(TEXT("stamp"),Before);
        return true;
    }
    static bool Valid(const FObject& Document)
    {
        const FObject* Db=nullptr;
        FString Tag;
        return Document && Document->TryGetStringField(TEXT("tag"),Tag) && !Tag.IsEmpty() &&
               Document->TryGetObjectField(TEXT("db"),Db) && (*Db)->HasTypedField<EJson::Array>(TEXT("shows")) &&
               (*Db)->HasTypedField<EJson::Array>(TEXT("stock"));
    }
    static FString ScheduleFile()
    {
        return Directory()/TEXT("Operations/Schedule.json");
    }
    static bool Store(const FString& Body,const TSharedRef<FJsonObject>& Out,int32& Code,bool Previous=false)
    {
        UE::FPlatformSystemWideMutex Guard(TEXT("TSAVOperationsCalendar"),FTimespan::FromMilliseconds(200));
        Code=503;
        if (!Guard.IsValid())return false;
        auto& Files=IFileManager::Get();
        const FString File=ScheduleFile(), Dir=FPaths::GetPath(File), Backup=File+TEXT(".bak");
        const bool Exists=Files.FileExists(*File);
        FString Tag=TEXT("new");
        FObject Old;
        Code=422;
        const auto Input=Body.IsEmpty()?FObject():Read(Body);
        if (!Body.IsEmpty() && !Valid(Input))return false;
        // Offer recovery only as an explicit, revision-checked operation. A
        // second instance may have repaired the schedule while the dialog was open.
        const bool Restoring=Input && Input->GetStringField(TEXT("tag")).StartsWith(TEXT("recover-"));
        if (Previous || Restoring)
        {
            Tag=TEXT("recover-")+Stamp(File)+TEXT("-")+Stamp(Backup);
            if (Previous)
            {
                FString Raw;
                if (Files.FileSize(*Backup)<=40000000 && FFileHelper::LoadFileToString(Raw,*Backup) && Valid(Old=Read(Raw)))
                    Out->SetObjectField(TEXT("db"),Old->GetObjectField(TEXT("db")));
                Out->SetStringField(TEXT("tag"),Tag);
                return true;
            }
        }
        else if (Exists)
        {
            FString Raw;
            if (Files.FileSize(*File)>40000000 || !FFileHelper::LoadFileToString(Raw,*File) || !Valid(Old=Read(Raw)))return false;
            Tag=Old->GetStringField(TEXT("tag"));
        }
        else if (Files.FileExists(*Backup))return false;
        if (Body.IsEmpty())
        {
            if (Old) Out->SetObjectField(TEXT("db"),Old->GetObjectField(TEXT("db")));
            List(Out);
            Out->SetBoolField(TEXT("review"),Reviewing());
        }
        else
        {
            if (Input->GetStringField(TEXT("tag"))!=Tag){Code=409;return false;}
            Tag=FGuid::NewGuid().ToString();
            Input->SetStringField(TEXT("tag"),Tag);
            FString Data;
            if (!FJsonSerializer::Serialize(Input.ToSharedRef(),TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Data))
                || FTCHARToUTF8(*Data).Length()>40000000)return false;
            Code=500;
            if (!Files.MakeDirectory(*Dir,true))return false;
            const FString Temp=FPaths::CreateTempFilename(*Dir,TEXT("schedule-"),TEXT(".tmp"));
            ON_SCOPE_EXIT { if (Files.FileExists(*Temp))Files.Delete(*Temp); };
            if (!FFileHelper::SaveStringToFile(Data,*Temp,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))return false;
            const FString Archive=Restoring?Dir/(TEXT("Schedule-before-recovery-")+Tag+TEXT(".json")):Backup;
            if (Exists && (Files.IsReadOnly(*File) || Files.Copy(*Archive,*File,!Restoring,false)!=COPY_OK))return false;
            if (!Files.Move(*File,*Temp,true,false))
            {
                if (Exists && !Files.FileExists(*File)) Files.Copy(*File,*Archive,false,false);
                return false;
            }
        }
        Out->SetStringField(TEXT("tag"),Tag);
        Out->SetStringField(TEXT("scheduleStamp"),Stamp(File));
        return true;
    }
}

void UTSAVPlanningSubsystem::CloseBeltpack()
{
    if(auto W=BeltpackWindow.Pin(); W && FSlateApplication::IsInitialized())
        W->RequestDestroyWindow();
    BeltpackWindow.Reset();
}

bool UTSAVPlanningSubsystem::HandleSchedule(const FString& Path,const FString& Body,TSharedRef<FJsonObject> Out,int32& Code)
{
    if (!ScheduleView.IsValid())return false;
    if(Path==TEXT("/api/desk/title"))
    {
        const auto Request=TSAVSchedule::Read(Body);
        const auto Window=ScheduleWindow.Pin();
        FString Page;
        if(!Window || !Request || !Request->TryGetStringField(TEXT("section"),Page)){Code=400;return false;}
        Window->SetTitle(TSAVSchedule::Title(Page));
        return true;
    }
    // This window has no desk token, account key, mic or socket. Its random
    // per-opening fragment pairs its controls with the current Operations UI.
    if(Path==TEXT("/api/desk/beltpack"))
    {
        const auto Request=TSAVSchedule::Read(Body);
        FString Action,Pair;
        if(!Request || !Request->TryGetStringField(TEXT("action"),Action))return false;
        if(Action==TEXT("close")){CloseBeltpack();return true;}
        FGuid Id;
        const auto Desk=ScheduleWindow.Pin();
        if(Action!=TEXT("open") || !Desk || !Desk->IsVisible() || !FSlateApplication::IsInitialized() ||
           !Request->TryGetStringField(TEXT("pair"),Pair) || !FGuid::ParseExact(Pair,EGuidFormats::Digits,Id))return false;
        CloseBeltpack();
        const FString Base=Origin+TEXT("/beltpack.html");
        auto View=SNew(SWebBrowser).InitialURL(Base+TEXT("#")+Id.ToString(EGuidFormats::Digits).ToLower())
            .ShowControls(false).ShowAddressBar(false).SupportsThumbMouseButtonNavigation(false)
            .BackgroundColor(FColor(11,20,32)).BrowserFrameRate(45)
            .OnBeforeNavigation_Lambda([Base](const FString& Next,const FWebNavigationRequest&)
            {
                return Next!=Base && !Next.StartsWith(Base+TEXT("#")) && Next!=TEXT("about:blank");
            })
            .OnBeforePopup_Lambda([](FString,FString){return true;});
        auto W=SNew(SWindow).Title(FText::FromString(TEXT("Crew beltpack   |   Event Production Planner")))
            .IsTopmostWindow(true).ClientSize(FVector2f(425,640)).MinWidth(315).MinHeight(310).AutoCenter(EAutoCenter::PreferredWorkArea)
            .SizingRule(ESizingRule::UserSized).SupportsMinimize(true).SupportsMaximize(true).UseOSWindowBorder(true);
        W->SetContent(View);
        BeltpackWindow=W;
        FSlateApplication::Get().AddWindow(W,true);
#if PLATFORM_WINDOWS
        // Unreal omits WS_EX_TOPMOST when creating windows with OS borders.
        // Raise just this window without moving it, resizing it or taking focus.
        if(const auto Native=W->GetNativeWindow())
        {
            if(const auto Handle=static_cast<HWND>(Native->GetOSWindowHandle()))
                ::SetWindowPos(Handle,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
        }
#endif
        Out->SetBoolField(TEXT("opened"),true);
        return true;
    }
    if (Path==TEXT("/api/desk/team"))return TSAVTeam::Handle(ScheduleWindow.Pin(),Body,Out,Code,TSAVSchedule::Reviewing());
    if (Path==TEXT("/api/desk/history"))return TSAVHistory::Request(TSAVSchedule::Directory(),TSAVSchedule::Read(Body),Out,Code);
    if (Path==TEXT("/api/desk/gear"))return TSAVSchedule::Gear(TSAVSchedule::Read(Body),Out,Code);
    if (Path==TEXT("/api/desk/list"))
    {
        TSAVSchedule::List(Out);
        Out->SetStringField(TEXT("scheduleStamp"),TSAVSchedule::Stamp(TSAVSchedule::ScheduleFile()));
        return true;
    }
    if (Path==TEXT("/api/desk/previous"))return TSAVSchedule::Store(FString(),Out,Code,true);
    if (Path==TEXT("/api/desk/load"))return TSAVSchedule::Store(FString(),Out,Code);
    if (Path==TEXT("/api/desk/save") && !Body.IsEmpty())return TSAVSchedule::Store(Body,Out,Code);
    return false;
}

void UTSAVPlanningSubsystem::SavedShowChanged()
{
    if (auto View=ScheduleView.Pin()) View->ExecuteJavascript(TEXT("window.dispatchEvent(new Event('tsavprojects'))"));
}

FString UTSAVPlanningSubsystem::OpenSchedule(bool Inventory, FName Focus)
{
    if (!FSlateApplication::IsInitialized() || !IWebBrowserModule::Get().IsWebModuleAvailable())
        return TEXT("Calendar unavailable. Keep the complete Engine folder beside the application.");
    const bool bCrew=Focus==TEXT("crew69") || Focus==TEXT("join69");
    const FString Ready=bCrew?TEXT("Crew is open in a separate window."):TEXT("Calendar and inventory open in a separate window.");
    const FString Section=Focus==TEXT("crew69")?TEXT("crew69"):Focus==TEXT("join69")?TEXT("join69"):
        Focus==TEXT("search65")?TEXT("search65"):Focus==TEXT("impact")?TEXT("impact"):Focus==TEXT("network")?TEXT("network"):Focus==TEXT("trace")?TEXT("trace"):Inventory?TEXT("inventory"):TEXT("calendar");
    if (auto Window=ScheduleWindow.Pin())
    {
        Window->SetTitle(TSAVSchedule::Title(Section));
        Window->ShowWindow();
        if (Window->IsWindowMinimized())Window->Restore();
        Window->BringToFront(true);
        if (auto View=ScheduleView.Pin())
            View->ExecuteJavascript(TEXT("window.dispatchEvent(new CustomEvent('tsavsection',{detail:'")+Section+TEXT("'}))"));
        return Ready;
    }
    const FString Server=OpenPlanner(false);
    if (!Listener)return Server;
    const FString Base=Origin+TEXT("/desk.html");
    auto View=SNew(SWebBrowser).InitialURL(Base+TEXT("#")+Secret+TEXT("!")+Section)
        .ShowControls(false).ShowAddressBar(false).SupportsThumbMouseButtonNavigation(false)
        .BackgroundColor(FColor(11,20,32)).BrowserFrameRate(45)
        .OnBeforeNavigation_Lambda([Base](const FString& Next,const FWebNavigationRequest&)
        {
            return Next!=Base && !Next.StartsWith(Base+TEXT("#")) && Next!=TEXT("about:blank");
        })
        .OnBeforePopup_Lambda([](FString,FString){return true;})
#if !UE_BUILD_SHIPPING
        .OnConsoleMessage_Lambda([](const FString& Message,const FString&,int32 Line,EWebBrowserConsoleLogSeverity)
        {
            if (TSAVSchedule::Reviewing())UE_LOG(LogTemp,Display,TEXT("TSAV_SCHEDULE [%d] %s"),Line,*Message.Left(250));
        })
#endif
        ;
    auto Window=SNew(SWindow).Title(TSAVSchedule::Title(Section))
        .ClientSize(FVector2f(1320,850)).MinWidth(680).MinHeight(480).AutoCenter(EAutoCenter::PreferredWorkArea)
        .SizingRule(ESizingRule::UserSized).SupportsMinimize(true).SupportsMaximize(true).UseOSWindowBorder(true);
    Window->SetContent(View);
    // Keep in-flight saves alive across closing and reopening this tool.
    Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateWeakLambda(this,[this](const TSharedRef<SWindow>& W)
    {
        CloseBeltpack();
        CrewRelay.Reset();
        DeskMicrophone.Reset();
        if(auto Browser=ScheduleView.Pin()) Browser->ExecuteJavascript(TEXT("window.dispatchEvent(new Event('tsavclosechannels'))"));
        W->HideWindow();
    }));
    ScheduleView=View; ScheduleWindow=Window;
    FSlateApplication::Get().AddWindow(Window,true);
    return Ready;
}
