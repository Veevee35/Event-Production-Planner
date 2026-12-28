// Copyright TSAV. All Rights Reserved.
#include "Project/TSAVPlanningSubsystem.h"
#include "Imports/TSAVFilePicker.h"
#include "Project/TSAVProjectSubsystem.h"
#include "UI/TSAVMainWidget.h"
#include "Workbench/TSAVWorkbench.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "SWebBrowser.h"
#include "IWebBrowserDialog.h"
#include "WebBrowserModule.h"
#include "Misc/MessageDialog.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "ImageUtils.h"
#include "ImageCore.h"
#include "TSAVStudyIO.h"
#include "TSAVAssetCache.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace TSAVPlannerWindows
{
    static const TMap<FString,FString> Names={
        {TEXT("overview"),TEXT("Show overview")},{TEXT("inventory"),TEXT("Inventory")},
        {TEXT("cable"),TEXT("Cable paths")},{TEXT("coverage"),TEXT("PA coverage")},
        {TEXT("pa"),TEXT("PA loads")},{TEXT("rigging"),TEXT("Truss & motors")},
        {TEXT("power"),TEXT("Power")},{TEXT("truck"),TEXT("Truck pack")},
        {TEXT("crew"),TEXT("Crew packets")},{TEXT("floor"),TEXT("Floor plan")},{TEXT("engineering"),TEXT("Engineering")},{TEXT("impact"),TEXT("Change impact")},{TEXT("analysis"),TEXT("Design checks")}};

    static FTSAVWorkbench* Workbench(UWorld* World)
    {
        if(!World || !FSlateApplication::IsInitialized())return nullptr;
        TArray<UUserWidget*> Widgets;
        UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Widgets,UTSAVMainWidget::StaticClass(),true);
        for(auto* Widget:Widgets)
            if(auto* Host=CastChecked<UTSAVMainWidget>(Widget)->GetWorkbench())return Host;
        return nullptr;
    }

    static FName Page(const FString& Department)
    {
        return FName(*(TEXT("ShowPlanner.")+Department));
    }

    // The view can have moved since it was created, including to a second monitor.
    static TSharedPtr<SWindow> CurrentWindow(const TWeakPtr<SWebBrowser>& View,const TWeakPtr<SWindow>& Legacy)
    {
        if(auto Browser=View.Pin();Browser && FSlateApplication::IsInitialized())
            if(auto Host=FSlateApplication::Get().FindWidgetWindow(Browser.ToSharedRef()))return Host;
        return Legacy.Pin();
    }
}

bool UTSAVPlanningSubsystem::HasPlannerViews() const
{
    if(PlannerView.IsValid())return true;
    for(const auto& Entry:Detached)if(Entry.Value.Browser.IsValid())return true;
    return false;
}

FString UTSAVPlanningSubsystem::ShowWindowFor(const FString& URL,const FString& Department,
                                             bool NewWindow,TOptional<FVector2D> DropPoint)
{
    using namespace TSAVPlannerWindows;
    if(!FSlateApplication::IsInitialized())return TEXT("Open the event in the desktop application.");
    for(auto It=Detached.CreateIterator();It;++It)
        if(!It.Value().Browser.IsValid())It.RemoveCurrent();
    const bool Floating=!Department.IsEmpty();
    const FString Desired=Floating?Department:NextTab;
    const auto* Destination=Detached.Find(Desired);
    const FName Key=Page(Destination?Desired:Department);
    auto* Host=Workbench(GetWorld());
    const auto Existing=Destination?Destination->Window.Pin():Floating?TSharedPtr<SWindow>():PlannerWindow.Pin();
    if(Existing || (Host && Host->FocusPage(Key)))
    {
        if(Existing)
        {
            Existing->ShowWindow();
            if(Existing->IsWindowMinimized())Existing->Restore();
            Existing->BringToFront(true);
        }
        if(auto Browser=Destination?Destination->Browser.Pin():PlannerView.Pin())
        {
            Browser->ExecuteJavascript(FString::Printf(TEXT("window.dispatchEvent(new CustomEvent('tsavopen',{detail:'%s'}))"),*Desired));
            NextTab.Reset();
        }
        return TEXT("Show planner is open. Drag a department tab away to open its own window.");
    }
    // Slate's browser view only creates a surface when the browser module is already loaded.
    // The standalone does not run the editor's WebBrowserWidget startup sequence.
    if(!IWebBrowserModule::Get().IsWebModuleAvailable())
        return TEXT("Show planner could not start. Keep the complete Engine folder beside the application.");
    const FString Caption=Floating?TSAVPlannerWindows::Names.FindChecked(Department):FString(TEXT("Show planner"));
    auto Browser=SNew(SWebBrowser).InitialURL(URL).ShowControls(false).ShowAddressBar(false)
        .BackgroundColor(FColor(11,20,32)).BrowserFrameRate(45).SupportsThumbMouseButtonNavigation(false)
        .OnBeforeNavigation_Lambda([Base=Origin+TEXT("/")](const FString& Next,const FWebNavigationRequest&)
        {
            return Next!=Base && !Next.StartsWith(Base+TEXT("#")) && Next!=TEXT("about:blank");
        })
        .OnBeforePopup_Lambda([](FString,FString){return true;})
        .OnShowDialog_Lambda([](const TWeakPtr<IWebBrowserDialog>& Weak)
        {
            auto D=Weak.Pin();
            if(!D.IsValid())return EWebBrowserDialogEventResponse::Ignore;
            const bool IsAlert=D->GetType()==EWebBrowserDialogType::Alert;
            const auto R=FMessageDialog::Open(IsAlert?EAppMsgType::Ok:EAppMsgType::YesNo,D->GetMessageText(),FText::FromString(TEXT("Show planner")));
            return IsAlert||R==EAppReturnType::Yes?EWebBrowserDialogEventResponse::Continue:EWebBrowserDialogEventResponse::Ignore;
        })
#if !UE_BUILD_SHIPPING
        .OnConsoleMessage_Lambda([](const FString& Message,const FString&,int32 Line,EWebBrowserConsoleLogSeverity)
        {
            if(FApp::IsUnattended()) UE_LOG(LogTemp,Display,TEXT("TSAV_DESK [%d] %s"),Line,*Message.Left(250));
        })
#endif
        ;
    if(Host && Host->OpenPage(Key,Caption,Browser,
        [Weak=TWeakObjectPtr<UTSAVPlanningSubsystem>(this),Department]{
            if(auto* Self=Weak.Get())Self->ClosePlannerTab(Department);
        },Floating && NewWindow,DropPoint))
    {
        if(Floating)Detached.FindOrAdd(Department).Browser=Browser;
        else PlannerView=Browser;
        return TEXT("Show planner is open. Drag a department to a tab bar or out to a new window.");
    }

    // Some standalone review modes run without a workbench.
    FVector2f Position(0,0),Size(1320,850);
    if(Floating)
    {
        const FVector2f P=DropPoint.IsSet()?FVector2f(DropPoint.GetValue()):FVector2f(FSlateApplication::Get().GetCursorPos());
        const auto Area=FSlateApplication::Get().GetWorkArea(FSlateRect(P.X,P.Y,P.X+1,P.Y+1));
        Size.X=FMath::Clamp(Area.Right-Area.Left-32.f,650.f,1220.f);
        Size.Y=FMath::Clamp(Area.Bottom-Area.Top-64.f,460.f,830.f);
        Position.X=FMath::Max(Area.Left,FMath::Min(P.X-140.f,Area.Right-Size.X-16.f));
        Position.Y=FMath::Max(Area.Top,FMath::Min(P.Y-18.f,Area.Bottom-Size.Y-48.f));
    }
    auto Window=SNew(SWindow)
        .Title(FText::FromString(Caption+TEXT("   |   Event Production Planner")))
        .ClientSize(Size).MinWidth(650).MinHeight(460)
        .AutoCenter(Floating?EAutoCenter::None:EAutoCenter::PreferredWorkArea)
        .AdjustInitialSizeAndPositionForDPIScale(!Floating).ScreenPosition(Position).SizingRule(ESizingRule::UserSized)
        .SupportsMinimize(true).SupportsMaximize(true).UseOSWindowBorder(true);
    Window->SetContent(Browser);
    if(Floating)
    {
        auto& Entry=Detached.FindOrAdd(Department);
        Entry.Window=Window;
        Entry.Browser=Browser;
        // Let the client finish saving or surface a conflict before discarding the view.
        Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateWeakLambda(this,[this,Department](const TSharedRef<SWindow>&)
        {
            ClosePlannerTab(Department);
        }));
    }
    else
    {
        PlannerWindow=Window;PlannerView=Browser;
        Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateLambda([](const TSharedRef<SWindow>& W){W->HideWindow();}));
    }
    FSlateApplication::Get().AddWindow(Window,true);
    return TEXT("Show planner is open. Drag a department tab away to open its own window.");
}

void UTSAVPlanningSubsystem::ClosePlannerTab(const FString& Department)
{
    // JS blurs the current field, waits for the plan save, and only then asks us
    // to remove the host. A failed save leaves the live editor available.
    auto View=Department.IsEmpty()?PlannerView.Pin():Detached.FindRef(Department).Browser.Pin();
    if(View && View->IsLoaded())
        View->ExecuteJavascript(TEXT("window.dispatchEvent(new Event('tsavdock'))"));
    else if(Department.IsEmpty())RemovePlannerTab();
    else DockDepartment(Department);
}

void UTSAVPlanningSubsystem::RemovePlannerTab()
{
    if(auto* Host=TSAVPlannerWindows::Workbench(GetWorld()))Host->RemovePage(TSAVPlannerWindows::Page(FString()));
    PlannerView.Reset();
}

bool UTSAVPlanningSubsystem::ControlWindow(const TSharedPtr<FJsonObject>& Request)
{
    FString Action,Tab;
    if(!Request->TryGetStringField(TEXT("action"),Action) || !Request->TryGetStringField(TEXT("tab"),Tab)
       || !TSAVPlannerWindows::Names.Contains(Tab))return false;
    const FString Base=Origin+TEXT("/#")+Secret;
    if(Action==TEXT("detach") || Action==TEXT("tab"))
    {
        if(!PlannerView.IsValid())return false;
        if(!Detached.Contains(Tab) && Detached.Num()>=TSAVPlannerWindows::Names.Num()-1)return false;
        // Browser pixels and Slate desktop coordinates can differ on a scaled
        // monitor. Capture the original drop even if the plan took time to save.
        TOptional<FVector2D> DropPoint;
        double X,Y;
        if(Request->TryGetNumberField(TEXT("dropX"),X) && Request->TryGetNumberField(TEXT("dropY"),Y) &&
           FMath::Abs(X)<100 && FMath::Abs(Y)<100)
        {
            const auto& G=PlannerView.Pin()->GetCachedGeometry();
            const auto Size=G.GetLocalSize();
            DropPoint=FVector2D(G.LocalToAbsolute(FVector2f(Size.X*X,Size.Y*Y)));
        }
        ShowWindowFor(Base+TEXT("!")+Tab,Tab,Action==TEXT("detach"),DropPoint);
        if(!Detached.Contains(Tab))return false;
        if(auto Root=PlannerView.Pin())
            Root->ExecuteJavascript(FString::Printf(TEXT("window.dispatchEvent(new CustomEvent('tsavtabout',{detail:'%s'}))"),*Tab));
    }
    else if(Action==TEXT("close") && PlannerView.IsValid() && !PlannerWindow.IsValid())RemovePlannerTab();
    else if(Action==TEXT("dock"))DockDepartment(Tab);
    else if(Action==TEXT("focus"))
    {
        NextTab=Tab;
        ShowWindowFor(Base);
    }
    else return false;
    return true;
}

void UTSAVPlanningSubsystem::DockDepartment(const FString& Department)
{
    FDepartmentWindow Entry;
    if(!Detached.RemoveAndCopyValue(Department,Entry))return;
    if(auto Window=Entry.Window.Pin())
    {
        Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
        Window->RequestDestroyWindow();
    }
    else if(auto* Host=TSAVPlannerWindows::Workbench(GetWorld()))
    {
        Host->RemovePage(TSAVPlannerWindows::Page(Department));
        if(!Host->FocusPage(TSAVPlannerWindows::Page(FString())))
        {
            // The main planner tab may have been closed independently.
            NextTab=Department;
            ShowWindowFor(Origin+TEXT("/#")+Secret);
            return;
        }
#if !UE_BUILD_SHIPPING
        if(Host->HasPage(TSAVPlannerWindows::Page(FString())) && !Host->HasPage(TSAVPlannerWindows::Page(Department)))
            UE_LOG(LogTemp,Display,TEXT("TSAV_PLANNER_TAB_PASS docked=%s"),*Department);
#endif
    }
    if(auto Main=PlannerWindow.Pin())
    {
        Main->ShowWindow();
        if(Main->IsWindowMinimized())Main->Restore();
        Main->BringToFront(true);
    }
    if(auto Root=PlannerView.Pin())
        Root->ExecuteJavascript(FString::Printf(TEXT("window.dispatchEvent(new CustomEvent('tsavtabin',{detail:'%s'}))"),*Department));
}

void UTSAVPlanningSubsystem::CloseWindow()
{
    CloseBeltpack();
    if(auto Window=ScheduleWindow.Pin(); Window && FSlateApplication::IsInitialized())
    {
        Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
        Window->RequestDestroyWindow();
    }
    ScheduleWindow.Reset(); ScheduleView.Reset();
    if(!PlannerView.IsValid() && !PlannerWindow.IsValid() && Detached.IsEmpty())return;
    auto* Host=TSAVPlannerWindows::Workbench(GetWorld());
    for(auto& Entry:Detached)
    {
        if(Host)Host->RemovePage(TSAVPlannerWindows::Page(Entry.Key));
        if(auto W=Entry.Value.Window.Pin();W && FSlateApplication::IsInitialized())
        {
            W->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
            W->RequestDestroyWindow();
        }
    }
    Detached.Reset();
    if(Host)Host->RemovePage(TSAVPlannerWindows::Page(FString()));
    if(auto Window=PlannerWindow.Pin();Window && FSlateApplication::IsInitialized())
    {
        Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
        Window->RequestDestroyWindow();
    }
    PlannerWindow.Reset();PlannerView.Reset();
}

int32 UTSAVPlanningSubsystem::Workspace65(bool Save)
{
    auto* Host=TSAVPlannerWindows::Workbench(GetWorld());
    if(!Host)return -1;
    if(auto W=ScheduleWindow.Pin())
    {
        auto File=FPaths::GeneratedConfigDir()/TEXT("Operations65.ini");
        if(Save)
        {
            FVector2D P=W->GetPositionInScreen(),S=W->GetSizeInScreen();
            FFileHelper::SaveStringToFile(FString::Printf(TEXT("%i %i %i %i"),int32(P.X),int32(P.Y),int32(S.X),int32(S.Y)),*File);
        }
        else
        {
            FString Values; TArray<FString> V;
            if(FFileHelper::LoadFileToString(Values,*File)&&Values.ParseIntoArrayWS(V)==4)
            {
                FSlateRect Area=FSlateApplication::Get().GetWorkArea(FSlateRect(FCString::Atoi(*V[0]),FCString::Atoi(*V[1]),FCString::Atoi(*V[0])+100,FCString::Atoi(*V[1])+100));
                W->ReshapeWindow({FMath::Clamp(float(FCString::Atoi(*V[0])),Area.Left,Area.Right-100),FMath::Clamp(float(FCString::Atoi(*V[1])),Area.Top,Area.Bottom-100)},
                  {double(FMath::Clamp(FCString::Atoi(*V[2]),600,12000)),double(FMath::Clamp(FCString::Atoi(*V[3]),360,8000))});
            }
        }
    }
    return Host->Layout65(Save,[this](FString Dept){
        if(Dept.IsEmpty())OpenPlanner();
        else if(TSAVPlannerWindows::Names.Contains(Dept)&&!Detached.Contains(Dept))
        {
            OpenPlanner();
            ShowWindowFor(Origin+TEXT("/#")+Secret+TEXT("!")+Dept,Dept,false);
            if(auto Main=PlannerView.Pin()) Main->ExecuteJavascript(FString::Printf(TEXT("window.dispatchEvent(new CustomEvent('tsavtabout',{detail:'%s'}))"),*Dept));
        }
    });
}

bool UTSAVPlanningSubsystem::HandleFiles(const FString& Path,const FString& Body,TSharedRef<FJsonObject> Out,int32& Code)
{
    if(Path==TEXT("/api/crew-copy"))
    {
        // Private invitations are a one-way clipboard write, never a saved export.
        TSharedPtr<FJsonObject> Message;
        FString Text;
        const auto Desk=ScheduleWindow.Pin();
        if(!Desk || !Desk->IsVisible() || FApp::IsUnattended() || Body.Len()>32768 ||
           !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body),Message) || !Message ||
           !Message->TryGetStringField(TEXT("text"),Text) || Text.IsEmpty() || Text.Len()>16384 ||
           FCString::Strlen(*Text)!=Text.Len()){Code=400;return false;}
        bool Copied=false;
#if PLATFORM_WINDOWS
        if(Desk->GetNativeWindow() && ::OpenClipboard(static_cast<HWND>(Desk->GetNativeWindow()->GetOSWindowHandle())))
        {
            // Opt the copied key out of Windows clipboard history and roaming.
            const auto Exclude=::RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
            const auto Put=[](uint32 Format,const void* Bytes,SIZE_T Size)
            {
                auto Memory=::GlobalAlloc(GMEM_MOVEABLE,Size);
                if(!Memory)return false;
                if(auto* Buffer=::GlobalLock(Memory))
                {
                    FMemory::Memcpy(Buffer,Bytes,Size);
                    ::GlobalUnlock(Memory);
                    if(::SetClipboardData(Format,Memory))return true;
                }
                ::GlobalFree(Memory);
                return false;
            };
            const uint32 Flag=1;
            Copied=Exclude && ::EmptyClipboard() && Put(Exclude,&Flag,sizeof(Flag)) &&
                   Put(CF_UNICODETEXT,*Text,(Text.Len()+1)*sizeof(TCHAR));
            ::CloseClipboard();
        }
#endif
        Out->SetBoolField(TEXT("ok"),Copied);
        return true;
    }
    const FString Directory=UTSAVProjectSubsystem::GetProjectsDirectory()/TEXT("Exports");
    auto& Files=IFileManager::Get();
    if(!Files.MakeDirectory(*Directory,true)){Code=500;return false;}
    if(Path==TEXT("/api/folder"))
    {
        FPlatformProcess::ExploreFolder(*Directory);
        return true;
    }
    TSharedPtr<FJsonObject> Input;
    FString Name,Content;
    Code=400;
    if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body),Input) || !Input ||
       !Input->TryGetStringField(TEXT("name"),Name) || Name.IsEmpty() || Name.Len()>120)return false;
    if(Path==TEXT("/api/package"))
    {
        if(!ScheduleView.IsValid() || FApp::IsUnattended())return false;
        const bool bRestore=Name==TEXT("restore");
        const FString Tool=FPaths::ConvertRelativePathToFull(FPaths::RootDir()/TEXT("ShowPlanner/PlannerPackage.exe"));
        FString Args=TEXT("--restore");
        if(!bRestore)
        {
            for(const TCHAR Ch:Name)
                if(!FChar::IsAlnum(Ch) && Ch!='-' && Ch!='.' && Ch!=' ' && Ch!='(' && Ch!=')')return false;
            if(!Name.StartsWith(TEXT("Production-transfer")) || !Name.EndsWith(TEXT(".json")) || !Files.FileExists(*(Directory/Name)))return false;
            Args=FString::Printf(TEXT("--create \"%s\""),*FPaths::ConvertRelativePathToFull(Directory/Name));
        }
        FProcHandle Process=FPlatformProcess::CreateProc(*Tool,*Args,true,false,false,nullptr,0,nullptr,nullptr);
        if(!Process.IsValid()){Code=500;return false;}
        FPlatformProcess::CloseProc(Process);
        Out->SetBoolField(TEXT("opened"),true);
        return true;
    }
    if(Path==TEXT("/api/pick"))
    {
        const bool bSurvey=Name==TEXT("obj") || Name==TEXT("xyz") || Name==TEXT("ply") || Name==TEXT("pts");
        const bool bRig=Name==TEXT("mvr") || Name==TEXT("gdtf");
        if((Name!=TEXT("json") && Name!=TEXT("csv") && Name!=TEXT("txt") && !bSurvey && !bRig && Name!=TEXT("media")) || FApp::IsUnattended())return false;
        FString Selected;
#if PLATFORM_WINDOWS
        FString Department;
        Input->TryGetStringField(TEXT("tab"),Department);
        const auto* Entry=Detached.Find(Department);
        auto W=Department==TEXT("desk")?ScheduleWindow.Pin():Entry?TSAVPlannerWindows::CurrentWindow(Entry->Browser,Entry->Window):
                     TSAVPlannerWindows::CurrentWindow(PlannerView,PlannerWindow);
        if(!W || !W->GetNativeWindow())return false;
        WCHAR Filename[4096]={};
        OPENFILENAMEW Pick={};
        Pick.lStructSize=sizeof(Pick);
        Pick.hwndOwner=static_cast<HWND>(W->GetNativeWindow()->GetOSWindowHandle());
        Pick.lpstrFile=Filename;Pick.nMaxFile=UE_ARRAY_COUNT(Filename);
        Pick.lpstrFilter=Name==TEXT("txt")?L"Script text\0*.txt\0":Name==TEXT("media")?L"Show media and profiles\0*.mp4;*.mov;*.webm;*.wav;*.mp3;*.flac;*.jpg;*.jpeg;*.png;*.gdtf;*.ies;*.mvr;*.obj;*.glb;*.stl;*.tsavmodel;*.tsavshow;*.csv;*.json\0":Name==TEXT("mvr")?L"MVR fixture rig\0*.mvr\0":Name==TEXT("gdtf")?L"GDTF profile\0*.gdtf\0":
            Name==TEXT("obj")?L"Photogrammetry OBJ\0*.obj\0":Name==TEXT("xyz")?L"Point cloud XYZ\0*.xyz\0":
            Name==TEXT("ply")?L"ASCII PLY\0*.ply\0":Name==TEXT("pts")?L"Point cloud PTS\0*.pts\0":
            Name==TEXT("csv")?L"CSV\0*.csv\0":L"Show plan\0*.json\0";
        Pick.lpstrInitialDir=*Directory;
        Pick.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST;
        if(!::GetOpenFileNameW(&Pick))return true;
        Selected=Filename;
#elif PLATFORM_MAC || PLATFORM_LINUX
        FString Error;
        if(!TSAVFiles::Choose(Selected,Error))
        {
            if(!Error.IsEmpty())Out->SetStringField(TEXT("issue"),Error);
            return true;
        }
#else
        return false;
#endif
        if(Name==TEXT("media"))return TSAVAssetCache::Select(Selected,Out);
        if(bRig)
        {
            if(!FPaths::GetExtension(Selected).Equals(Name,ESearchCase::IgnoreCase))return false;
            return TSAVStudyIO::ReadRig(Selected,Name,Out);
        }
        // Room orders and their issued crew packets travel together in JSON.
        // Keep the narrower inventory upload limit independent of plan size.
        const int64 PickLimit=bSurvey?32000000:Name==TEXT("json")?40000000:8000000;
        if(!FPaths::GetExtension(Selected).Equals(Name,ESearchCase::IgnoreCase) ||
            Files.FileSize(*Selected)>PickLimit || !FFileHelper::LoadFileToString(Content,*Selected)){Code=422;return false;}
        if(bSurvey && (Content.Contains(TEXT("format binary_")) || FCString::Strlen(*Content)!=Content.Len()))
        {
            Out->SetStringField(TEXT("issue"),TEXT("Export the point cloud as ASCII XYZ, PTS or PLY first."));
            return true;
        }
        Out->SetStringField(TEXT("text"),Content);
        return true;
    }
    if(!Input->TryGetStringField(TEXT("text"),Content))return false;
    FString Ext=FPaths::GetExtension(Name);
    if(Ext!=TEXT("json") && Ext!=TEXT("csv") && Ext!=TEXT("html") && Ext!=TEXT("ics") && Ext!=TEXT("png"))return false;
    FString Stem=FPaths::GetBaseFilename(Name);
    for(TCHAR C : Stem)if(!FChar::IsAlnum(C) && C!='-' && C!='_' && C!=' ')return false;
    if(Stem.IsEmpty() || Name!=Stem+TEXT(".")+Ext || !FPaths::ValidatePath(Name))return false;
    bool Mobile=false;
    if(Input->TryGetBoolField(TEXT("offline"),Mobile) && Mobile)
    {
        // The executable code is always the shipped reader. Planner text
        // crosses this boundary only as escaped inert JSON, never as markup.
        if(!ScheduleView.IsValid() || Name!=TEXT("Field-guide.html"))return false;
        FString Reader;
        if(!FFileHelper::LoadFileToString(Reader,*(FPaths::RootDir()/TEXT("ShowPlanner/field.js"))) &&
           !FFileHelper::LoadFileToString(Reader,*(FPaths::ProjectDir()/TEXT("Build/ShowPlanner/field.js"))))return false;
        FString Scanner;
        if(!FFileHelper::LoadFileToString(Scanner,*(FPaths::RootDir()/TEXT("ShowPlanner/jsQR.js"))) &&
           !FFileHelper::LoadFileToString(Scanner,*(FPaths::ProjectDir()/TEXT("Build/ShowPlanner/jsQR.js"))))return false;
        Reader=Scanner+TEXT("\n;\n")+Reader;
        const FString Nonce=FGuid::NewGuid().ToString(EGuidFormats::Digits);
        Content.ReplaceInline(TEXT("<"),TEXT("\\u003c"),ESearchCase::CaseSensitive);
        Content=FString::Printf(TEXT("<!doctype html><html lang=en><meta charset=utf-8><meta name=viewport content=\"width=device-width, initial-scale=1\"><meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'; script-src 'nonce-%s'; base-uri 'none'; form-action 'none'\"><title>Field guide</title><body><script type=application/json id=packet>%s</script><main id=field></main><script nonce=\"%s\">%s</script></body></html>"),*Nonce,*Content,*Nonce,*Reader);
    }
    else if(Ext==TEXT("html"))
        Content=TEXT("<!doctype html><meta charset=utf-8><meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'; img-src data:; base-uri 'none'; form-action 'none'\"><title>Production export</title>")+Content;
    const FString File=Directory/Name;
    FString Target=File;
    int32 N=1;
    while(Files.FileExists(*Target) && N<10000)Target=Directory/FString::Printf(TEXT("%s (%d).%s"),*Stem,++N,*Ext);
    if(Ext==TEXT("png"))
    {
        if(!TSAVStudyIO::SavePattern(Content,Target,Files)){Code=422;return false;}
    }
    else if(!FFileHelper::SaveStringToFile(Content,*Target,Ext==TEXT("csv")?FFileHelper::EEncodingOptions::ForceUTF8:FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&Files,FILEWRITE_NoReplaceExisting))
    {Code=500;return false;}
    Out->SetStringField(TEXT("file"),FPaths::GetCleanFilename(Target));
    return true;
}

#if !UE_BUILD_SHIPPING
bool UTSAVPlanningSubsystem::CaptureWindow()
{
    auto W=ScheduleWindow.IsValid()?ScheduleWindow.Pin():TSAVPlannerWindows::CurrentWindow(PlannerView,PlannerWindow);
    if(!W.IsValid() || !W->IsVisible())return false;
    TArray<FColor> Data;FIntVector Size;
    if(!FSlateApplication::Get().TakeScreenshot(W.ToSharedRef(),Data,Size)||Data.IsEmpty())return false;
    for(auto& Pixel:Data)Pixel.A=255;
    const FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ShowPlanner.png"));
    return FImageUtils::SaveImageByExtension(*File,FImageView(Data.GetData(),Size.X,Size.Y));
}
#endif

void UTSAVPlanningSubsystem::NotifyViews(const FString& Script)
{
    if(auto Browser=PlannerView.Pin())Browser->ExecuteJavascript(Script);
    for(const auto& Entry:Detached)
        if(auto Browser=Entry.Value.Browser.Pin())Browser->ExecuteJavascript(Script);
}

void UTSAVPlanningSubsystem::UnitsChanged()
{
    NotifyViews(TEXT("window.dispatchEvent(new Event('tsavunits'))"));
}

void UTSAVPlanningSubsystem::CablesChanged()
{
    NotifyViews(TEXT("window.dispatchEvent(new Event('tsavwire'))"));
}
