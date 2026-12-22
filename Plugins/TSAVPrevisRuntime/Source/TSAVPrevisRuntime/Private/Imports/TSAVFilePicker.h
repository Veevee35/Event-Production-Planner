// Copyright TSAV. All Rights Reserved.
#pragma once

#if PLATFORM_MAC || PLATFORM_LINUX
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/Paths.h"

namespace TSAVFiles
{
    // DesktopPlatform is an editor module. Call the system chooser directly in
    // shipping builds. No input or filename is interpolated into a shell command.
    inline bool Choose(FString& Path, FString& Error)
    {
        Error.Reset();
        Path.Reset();
        if (FApp::IsUnattended()) return false;
#if PLATFORM_MAC
        const TCHAR* Tool=TEXT("/usr/bin/osascript");
        const TCHAR* Args=TEXT("-e \"POSIX path of (choose file)\"");
#else
        const bool Zenity=FPaths::FileExists(TEXT("/usr/bin/zenity"));
        const TCHAR* Tool=Zenity ? TEXT("/usr/bin/zenity") : TEXT("/usr/bin/kdialog");
        const TCHAR* Args=Zenity ? TEXT("--file-selection") : TEXT("--getopenfilename");
        if (!FPaths::FileExists(Tool))
        {
            Error=TEXT("Install Zenity or KDialog to choose local files.");
            return false;
        }
#endif
        int32 Code=-1;
        FString Details;
        if (!FPlatformProcess::ExecProcess(Tool,Args,&Code,&Path,&Details) || (Code!=0 && Code!=1))
        {
            Error=TEXT("Could not open the system file chooser.");
            return false;
        }
        if (Code!=0) return false; // Cancel
        Path.RemoveFromEnd(TEXT("\n"));
        Path.RemoveFromEnd(TEXT("\r"));
        if (Path.IsEmpty()) return false;
        if (FPaths::IsRelative(Path) || Path.Contains(TEXT("\n")) || Path.Contains(TEXT("\r")) || !FPaths::FileExists(Path))
        {
            Error=TEXT("Choose a readable local file.");
            return false;
        }
        return true;
    }
}
#endif
