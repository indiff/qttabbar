//    This file is part of QTTabBar, a shell extension for Microsoft Windows Explorer.
//    Copyright (C) 2007-2025  Quizo, Paul Accisano, indiff
//
//    QTTabBar is free software: you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation, either version 3 of the License, or
//    (at your option) any later version.
//
//    QTTabBar is distributed in the hope that it will be useful,
//    but WITHOUT ANY WARRANTY; without even the implied warranty of
//    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//    GNU General Public License for more details.
//
//    You should have received a copy of the GNU General Public License
//    along with QTTabBar.  If not, see <http://www.gnu.org/licenses/>.

#include "efcompat.h"

#include <shellapi.h>
#include <shlobj.h>
#include <strsafe.h>

#include <vector>

namespace {

HWND gOutputWindow = nullptr;

void WriteStdoutUtf8(const std::string& utf8) {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!output || output == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    WriteFile(output, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
}

} // namespace

std::wstring ExePath() {
    wchar_t buffer[MAX_PATH];
    DWORD copied = GetModuleFileNameW(nullptr, buffer, ARRAYSIZE(buffer));
    if (copied == 0)
        return std::wstring();
    if (copied < ARRAYSIZE(buffer))
        return std::wstring(buffer, copied);

    std::vector<wchar_t> heap(1024);
    for (;;) {
        heap.resize(heap.size() * 2);
        copied = GetModuleFileNameW(nullptr, heap.data(), static_cast<DWORD>(heap.size()));
        if (copied == 0)
            return std::wstring();
        if (copied < heap.size())
            return std::wstring(heap.data(), copied);
    }
}

std::wstring ExeDir() {
    std::wstring path = ExePath();
    const wchar_t* slash = wcsrchr(path.c_str(), L'\\');
    return slash ? path.substr(0, static_cast<size_t>(slash - path.c_str())) : std::wstring();
}

std::wstring JoinPath(const std::wstring& base, const wchar_t* leaf) {
    if (base.empty())
        return leaf ? std::wstring(leaf) : std::wstring();
    std::wstring result = base;
    if (result.back() != L'\\')
        result.push_back(L'\\');
    if (leaf)
        result.append(leaf);
    return result;
}

std::wstring BaseNameOf(const std::wstring& path) {
    const wchar_t* slash = wcsrchr(path.c_str(), L'\\');
    return slash ? std::wstring(slash + 1) : path;
}

bool FileExists(const std::wstring& path) {
    if (path.empty())
        return false;
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool EnsureDirectoryTree(const std::wstring& path) {
    if (path.empty())
        return false;
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY))
        return true;
    int result = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return result == ERROR_SUCCESS || result == ERROR_ALREADY_EXISTS ||
           result == ERROR_FILE_EXISTS;
}

bool RemoveDirectoryTree(const std::wstring& path) {
    if (path.empty())
        return true;
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return true;
    }

    WIN32_FIND_DATAW data{};
    std::wstring pattern = JoinPath(path, L"*");
    HANDLE find = FindFirstFileW(pattern.c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0)
                continue;
            std::wstring child = JoinPath(path, data.cFileName);
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveDirectoryTree(child);
            } else {
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    return RemoveDirectoryW(path.c_str()) != FALSE || GetLastError() == ERROR_FILE_NOT_FOUND;
}

std::wstring FormatWin32Error(DWORD error) {
    wchar_t buffer[512];
    StringCchPrintfW(buffer, ARRAYSIZE(buffer), L"error %lu", error);

    wchar_t message[512];
    if (FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, error, 0, message, ARRAYSIZE(message), nullptr)) {
        std::wstring text(message);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' ||
                                 text.back() == L'.' || text.back() == L' ')) {
            text.pop_back();
        }
        StringCchPrintfW(buffer, ARRAYSIZE(buffer), L"error %lu: %s", error, text.c_str());
    }
    return std::wstring(buffer);
}

bool IsElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;

    TOKEN_ELEVATION elevation{};
    DWORD size = sizeof(elevation);
    bool elevated = GetTokenInformation(token, TokenElevation, &elevation, size, &size) &&
                    elevation.TokenIsElevated != 0;
    CloseHandle(token);
    return elevated;
}

int RelaunchElevated(const std::wstring& parameters) {
    std::wstring exe = ExePath();
    if (exe.empty())
        return -1;
    std::wstring workingDir = ExeDir();

    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = exe.c_str();
    info.lpParameters = parameters.c_str();
    info.lpDirectory = workingDir.c_str();
    info.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&info)) {
        OutLine(L"Elevation was cancelled or failed: " + FormatWin32Error(GetLastError()));
        return -1;
    }

    if (!info.hProcess)
        return 0;

    WaitForSingleObject(info.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(info.hProcess, &exitCode);
    CloseHandle(info.hProcess);
    return static_cast<int>(exitCode);
}

bool EnablePrivilege(const wchar_t* name) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return false;

    LUID luid{};
    if (!LookupPrivilegeValueW(nullptr, name, &luid)) {
        CloseHandle(token);
        return false;
    }

    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Luid = luid;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    SetLastError(ERROR_SUCCESS);
    bool ok = AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges),
                                    nullptr, nullptr) != FALSE &&
              GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ok;
}

bool EnableDebugPrivilege() {
    return EnablePrivilege(SE_DEBUG_NAME);
}

// explorer.exe runs as the logged-on user (medium integrity) while the payload
// and the logs folder are created by SYSTEM during setup. The inherited ACL
// from ProgramData does not allow that user to write logs, so grant BUILTIN\Users
// modify rights on the logs folder explicitly (best effort, SID form is
// locale-independent).
bool EnsureLogsWritable() {
    std::wstring logDir = JoinPath(ExeDir(), L"logs");
    if (!EnsureDirectoryTree(logDir))
        return false;
    if (!FileExists(logDir))
        return false;

    std::wstring cmd = L"icacls.exe \"" + logDir +
                       L"\" /grant *S-1-5-32-545:(OI)(CI)M /T /C /Q";
    DWORD code = 0;
    if (!RunHidden(cmd, 15000, &code))
        return false;
    return code == 0;
}

// explorer.exe keeps the classic DLL mapped while it runs, so the file cannot be
// deleted during an MSI uninstall. Queue it for the next boot instead.
bool ScheduleDeleteOnReboot(const std::wstring& path) {
    if (!FileExists(path))
        return true;
    if (MoveFileExW(path.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT))
        return true;
    return false;
}

bool RunHidden(const std::wstring& commandLine, DWORD timeoutMs, DWORD* exitCode) {
    if (exitCode)
        *exitCode = static_cast<DWORD>(-1);

    std::wstring mutableLine = commandLine;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, mutableLine.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        return false;
    }

    DWORD wait = WaitForSingleObject(process.hProcess, timeoutMs);
    DWORD code = static_cast<DWORD>(-1);
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);

    if (exitCode)
        *exitCode = code;
    return wait == WAIT_OBJECT_0;
}

void SetOutputWindow(HWND window) {
    gOutputWindow = window;
}

void Out(const std::wstring& text) {
    if (text.empty())
        return;
    if (gOutputWindow) {
        auto* output = new std::wstring(text);
        if (!PostMessageW(gOutputWindow, kGuiOutputMessage, 0,
                          reinterpret_cast<LPARAM>(output)))
            delete output;
        return;
    }
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!output || output == INVALID_HANDLE_VALUE)
        return;

    if (GetFileType(output) == FILE_TYPE_CHAR) {
        DWORD written = 0;
        WriteConsoleW(output, text.c_str(), static_cast<DWORD>(text.size()), &written, nullptr);
        return;
    }

    int needed = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                     nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
        return;
    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        utf8.data(), needed, nullptr, nullptr);
    WriteStdoutUtf8(utf8);
}

void OutLine(const std::wstring& text) {
    Out(text + L"\r\n");
}

void LogLine(const std::wstring& text) {
    SYSTEMTIME local{};
    GetLocalTime(&local);

    wchar_t line[1200];
    StringCchPrintfW(line, ARRAYSIZE(line), L"%04u-%02u-%02u %02u:%02u:%02u [%lu] %s\r\n",
                     local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute,
                     local.wSecond, GetCurrentProcessId(), text.c_str());

    OutputDebugStringW(line);
    if (!text.empty())
        OutLine(text);

    std::wstring logDir = JoinPath(ExeDir(), L"logs");
    EnsureDirectoryTree(logDir);
    std::wstring path = JoinPath(logDir, L"efcompat-tool.log");

    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;

    int needed = WideCharToMultiByte(CP_UTF8, 0, line, -1, nullptr, 0, nullptr, nullptr);
    if (needed > 1) {
        std::string utf8(static_cast<size_t>(needed), '\0');
        WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8.data(), needed, nullptr, nullptr);
        DWORD written = 0;
        WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size() - 1), &written, nullptr);
    }
    CloseHandle(file);
}

std::wstring Format(const wchar_t* fmt, ...) {
    wchar_t buffer[1024];
    va_list args;
    va_start(args, fmt);
    StringCchVPrintfW(buffer, ARRAYSIZE(buffer), fmt, args);
    va_end(args);
    return std::wstring(buffer);
}
