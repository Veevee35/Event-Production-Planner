// Copyright TSAV. All Rights Reserved.
#include "Project/TSAVPlanningSubsystem.h"
#include "Project/TSAVProjectSubsystem.h"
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
        {TEXT("power"),TEXT("Power")},{TEXT("truck"),TEXT("Truck pack")}};
}

FString UTSAVPlanningSubsystem::ShowWindowFor(const FString& URL,const FString& Department)
{
    if(!FSlateApplication::IsInitialized())return TEXT("Open the event in the desktop application.");
    const bool Floating=!Department.IsEmpty();
    const auto* Destination=Detached.Find(Floating?Department:NextTab);
    TSharedPtr<SWindow> Existing;
    if(Destination)Existing=Destination->Window.Pin();
    else if(!Floating)Existing=PlannerWindow.Pin();
    if(Existing)
    {
        Existing->ShowWindow();
        if(Existing->IsWindowMinimized())Existing->Restore();
        Existing->BringToFront(true);
        if(auto Browser=Destination?Destination->Browser.Pin():PlannerView.Pin())
        {
            Browser->ExecuteJavascript(FString::Printf(TEXT("window.dispatchEvent(new CustomEvent('tsavopen',{detail:'%s'}))"),*NextTab));
            NextTab.Reset();
        }
        return TEXT("Show planner is open. Drag a department tab away to open its own window.");
    }
    // Slate's browser view only creates a surface when the browser module is already loaded.
    // The standalone does not run the editor's WebBrowserWidget startup sequence.
    if(!IWebBrowserModule::Get().IsWebModuleAvailable())
        return TEXT("Show planner could not start. Keep the complete Engine folder beside the application.");
    FVector2f Position(0,0),Size(1320,850);
    if(Floating)
    {
        const FVector2f P=FSlateApplication::Get().GetCursorPos();
        const auto Area=FSlateApplication::Get().GetWorkArea(FSlateRect(P.X,P.Y,P.X+1,P.Y+1));
        Size.X=FMath::Clamp(Area.Right-Area.Left-32.f,650.f,1220.f);
        Size.Y=FMath::Clamp(Area.Bottom-Area.Top-64.f,460.f,830.f);
        Position.X=FMath::Max(Area.Left,FMath::Min(P.X-140.f,Area.Right-Size.X-16.f));
        Position.Y=FMath::Max(Area.Top,FMath::Min(P.Y-18.f,Area.Bottom-Size.Y-48.f));
    }
    const FString Caption=Floating?TSAVPlannerWindows::Names.FindChecked(Department):FString(TEXT("Show planner"));
    auto Window=SNew(SWindow)
        .Title(FText::FromString(Caption+TEXT("   |   Event Production Planner")))
        .ClientSize(Size).MinWidth(650).MinHeight(460)
        .AutoCenter(Floating?EAutoCenter::None:EAutoCenter::PreferredWorkArea)
        .AdjustInitialSizeAndPositionForDPIScale(!Floating).ScreenPosition(Position).SizingRule(ESizingRule::UserSized)
        .SupportsMinimize(true).SupportsMaximize(true).UseOSWindowBorder(true);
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
    Window->SetContent(Browser);
    if(Floating)
    {
        auto& Entry=Detached.FindOrAdd(Department);
        Entry.Window=Window;
        Entry.Browser=Browser;
        // Let the client finish saving or surface a conflict before discarding the view.
        Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateWeakLambda(this,[this,Department](const TSharedRef<SWindow>&)
        {
            auto View=Detached.FindRef(Department).Browser.Pin();
            if(View && View->IsLoaded())View->ExecuteJavascript(TEXT("window.dispatchEvent(new Event('tsavdock'))"));
            else
            {
                const FString Key=Department;
                DockDepartment(Key);
            }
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

bool UTSAVPlanningSubsystem::ControlWindow(const TSharedPtr<FJsonObject>& Request)
{
    FString Action,Tab;
    if(!Request->TryGetStringField(TEXT("action"),Action) || !Request->TryGetStringField(TEXT("tab"),Tab)
       || !TSAVPlannerWindows::Names.Contains(Tab))return false;
    const FString Base=Origin+TEXT("/#")+Secret;
    if(Action==TEXT("detach"))
    {
        if(!Detached.Contains(Tab) && Detached.Num()>=TSAVPlannerWindows::Names.Num()-1)return false;
        ShowWindowFor(Base+TEXT("!")+Tab,Tab);
        if(!Detached.Contains(Tab))return false;
        if(auto Root=PlannerView.Pin())
            Root->ExecuteJavascript(FString::Printf(TEXT("window.dispatchEvent(new CustomEvent('tsavtabout',{detail:'%s'}))"),*Tab));
    }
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
    for(auto& Entry:Detached)
    {
        if(auto W=Entry.Value.Window.Pin();W && FSlateApplication::IsInitialized())
        {
            W->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
            W->RequestDestroyWindow();
        }
    }
    Detached.Reset();
    if(auto Window=PlannerWindow.Pin();Window && FSlateApplication::IsInitialized())
    {
        Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
        Window->RequestDestroyWindow();
    }
    PlannerWindow.Reset();PlannerView.Reset();
}

bool UTSAVPlanningSubsystem::HandleFiles(const FString& Path,const FString& Body,TSharedRef<FJsonObject> Out,int32& Code)
{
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
    if(Path==TEXT("/api/pick"))
    {
#if PLATFORM_WINDOWS
        if((Name!=TEXT("json") && Name!=TEXT("csv")) || FApp::IsUnattended())return false;
        FString Department;
        Input->TryGetStringField(TEXT("tab"),Department);
        auto W=Detached.Contains(Department)?Detached.FindChecked(Department).Window.Pin():PlannerWindow.Pin();
        if(!W || !W->GetNativeWindow())return false;
        WCHAR Filename[4096]={};
        OPENFILENAMEW Pick={};
        Pick.lStructSize=sizeof(Pick);
        Pick.hwndOwner=static_cast<HWND>(W->GetNativeWindow()->GetOSWindowHandle());
        Pick.lpstrFile=Filename;Pick.nMaxFile=UE_ARRAY_COUNT(Filename);
        Pick.lpstrFilter=Name==TEXT("csv")?L"Stock CSV\0*.csv\0":L"Show plan\0*.json\0";
        Pick.lpstrInitialDir=*Directory;
        Pick.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST;
        if(::GetOpenFileNameW(&Pick))
        {
            if(!FPaths::GetExtension(Filename).Equals(Name,ESearchCase::IgnoreCase) ||
                Files.FileSize(Filename)>8000000 || !FFileHelper::LoadFileToString(Content,Filename)){Code=422;return false;}
            Out->SetStringField(TEXT("text"),Content);
        }
        return true;
#else
        return false;
#endif
    }
    if(!Input->TryGetStringField(TEXT("text"),Content))return false;
    FString Ext=FPaths::GetExtension(Name);
    if(Ext!=TEXT("json") && Ext!=TEXT("csv") && Ext!=TEXT("html"))return false;
    FString Stem=FPaths::GetBaseFilename(Name);
    for(TCHAR C : Stem)if(!FChar::IsAlnum(C) && C!='-' && C!='_' && C!=' ')return false;
    if(Stem.IsEmpty() || Name!=Stem+TEXT(".")+Ext || !FPaths::ValidatePath(Name))return false;
    if(Ext==TEXT("html"))
        Content=TEXT("<!doctype html><meta charset=utf-8><meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'\"><title>Truck pack</title>")+Content;
    const FString File=Directory/Name;
    FString Target=File;
    int32 N=1;
    while(Files.FileExists(*Target) && N<10000)Target=Directory/FString::Printf(TEXT("%s (%d).%s"),*Stem,++N,*Ext);
    if(!FFileHelper::SaveStringToFile(Content,*Target,Ext==TEXT("csv")?FFileHelper::EEncodingOptions::ForceUTF8:FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&Files,FILEWRITE_NoReplaceExisting))
    {Code=500;return false;}
    Out->SetStringField(TEXT("file"),FPaths::GetCleanFilename(Target));
    return true;
}

#if !UE_BUILD_SHIPPING
bool UTSAVPlanningSubsystem::CaptureWindow()
{
    auto W=PlannerWindow.Pin();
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
