// Immediate x64 Windows Installer action. Probe the actual per-user install,
// including the child process that can outlive Unreal's root bootstrapper.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <msiquery.h>
#include <strsafe.h>

static UINT stop_upgrade(MSIHANDLE install, LPCWSTR message)
{
    MSIHANDLE record = MsiCreateRecord(0);
    if (record) {
        MsiRecordSetStringW(record, 0, message);
        MsiProcessMessage(install, INSTALLMESSAGE_ERROR, record);
        MsiCloseHandle(record);
    }
    return ERROR_INSTALL_FAILURE;
}

__declspec(dllexport) UINT __stdcall CheckPlannerClosed(MSIHANDLE install)
{
    static const LPCWSTR images[] = {
        L"Event Production Planner.exe",
        L"LiveEventTest.exe",
        L"LiveEventTest\\Binaries\\Win64\\LiveEventTest-Win64-Shipping.exe",
        L"LiveEventTest\\Binaries\\Win64\\LiveEventTest.exe"
    };
    static const WCHAR unavailable[] =
        L"Setup could not check the existing installation. Close Event Production Planner, "
        L"check your access to its program folder and run the upgrade again.";
    WCHAR path[32768];
    DWORD length = ARRAYSIZE(path);
    if (MsiGetTargetPathW(install, L"INSTALLDIR", path, &length) != ERROR_SUCCESS ||
        !length || path[length - 1] != L'\\') {
        return stop_upgrade(install, unavailable);
    }
    for (size_t i = 0; i < ARRAYSIZE(images); ++i) {
        if (FAILED(StringCchCopyW(path + length, ARRAYSIZE(path) - length, images[i])))
            return stop_upgrade(install, unavailable);

        // Windows denies write access to mapped executable images. OPEN_EXISTING
        // never creates or truncates a file. Never write, close or kill the app.
        HANDLE file = CreateFileW(path, FILE_WRITE_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
            continue;
        }
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            continue;  // Older releases may lack one of the launchers.
        if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION) {
            return stop_upgrade(install,
                L"Event Production Planner is still open or in use. Save your show, "
                L"close the app and run the upgrade again. No files have been changed.");
        }
        return stop_upgrade(install, unavailable);
    }
    return ERROR_SUCCESS;
}
