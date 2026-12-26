#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <shlobj.h>
#include <string>

#include "payload_tag.h"

#define IDR_PAYLOAD 101

static bool fileExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static bool createDirs(const std::wstring& path) {
    int res = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return res == ERROR_SUCCESS || res == ERROR_FILE_EXISTS || res == ERROR_ALREADY_EXISTS;
}

static std::wstring getLocalAppData() {
    wchar_t buf[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) {
        return std::wstring(buf);
    }
    DWORD len = GetEnvironmentVariableW(L"TEMP", buf, MAX_PATH);
    return (len > 0 && len < MAX_PATH) ? std::wstring(buf) : L".";
}

static bool writeResourceToFile(int resId, const std::wstring& outPath) {
    HRSRC hrsrc = FindResourceW(nullptr, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hrsrc) return false;
    HGLOBAL hglob = LoadResource(nullptr, hrsrc);
    if (!hglob) return false;
    DWORD size = SizeofResource(nullptr, hrsrc);
    const void* data = LockResource(hglob);
    if (!data || size == 0) return false;

    HANDLE hFile = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    const BYTE* ptr = static_cast<const BYTE*>(data);
    DWORD remaining = size;
    while (remaining > 0) {
        DWORD written = 0;
        if (!WriteFile(hFile, ptr, remaining, &written, nullptr) || written == 0) {
            CloseHandle(hFile);
            DeleteFileW(outPath.c_str());
            return false;
        }
        ptr += written;
        remaining -= written;
    }
    CloseHandle(hFile);
    return true;
}

static bool runHiddenAndWait(std::wstring cmdLine, const std::wstring& workDir) {
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, cmdLine.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr,
                        workDir.empty() ? nullptr : workDir.c_str(),
                        &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return exitCode == 0;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR lpCmdLine, int) {
    std::wstring baseDir = getLocalAppData() + L"\\kore\\run\\" + KORE_PAYLOAD_TAG;
    std::wstring exePath = baseDir + L"\\kore.exe";
    std::wstring stampPath = baseDir + L"\\.extracted";

    if (!fileExists(exePath) || !fileExists(stampPath)) {
        if (!createDirs(baseDir)) {
            MessageBoxW(nullptr, L"Failed to create runtime directory.", L"kore", MB_ICONERROR);
            return 1;
        }
        std::wstring zipPath = baseDir + L"\\kore-payload.zip";
        if (!writeResourceToFile(IDR_PAYLOAD, zipPath)) {
            MessageBoxW(nullptr, L"Failed to unpack embedded runtime payload.", L"kore", MB_ICONERROR);
            return 1;
        }
        std::wstring cmd = L"\"C:\\Windows\\System32\\tar.exe\" -xf \"" + zipPath + L"\" -C \"" + baseDir + L"\"";
        bool ok = runHiddenAndWait(cmd, baseDir);
        DeleteFileW(zipPath.c_str());
        if (!ok || !fileExists(exePath)) {
            MessageBoxW(nullptr, L"Failed to extract embedded kore payload.", L"kore", MB_ICONERROR);
            return 1;
        }
        HANDLE hStamp = CreateFileW(stampPath.c_str(), GENERIC_WRITE, 0, nullptr,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hStamp != INVALID_HANDLE_VALUE) {
            CloseHandle(hStamp);
        }
    }

    std::wstring launchCmd = L"\"" + exePath + L"\"";
    if (lpCmdLine && lpCmdLine[0] != L'\0') {
        launchCmd += L" ";
        launchCmd += lpCmdLine;
    }

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exePath.c_str(), launchCmd.data(), nullptr, nullptr, FALSE,
                        0, nullptr, baseDir.c_str(), &si, &pi)) {
        MessageBoxW(nullptr, L"Failed to launch kore.exe.", L"kore", MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
