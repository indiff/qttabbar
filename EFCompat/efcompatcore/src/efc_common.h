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

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

#include <string>
#include <vector>

namespace efc {

// ---------------------------------------------------------------------------
// ABI / build requirements
// ---------------------------------------------------------------------------
constexpr int kAbiVersion = 3;      // bump when the exported functions change
constexpr DWORD kMinimumBuild = 26100;  // Windows 11 24H2

// Result codes returned by the exported entry points.
enum Result {
    kOk = 0,
    kErrArg = 1,
    kErrUnsupportedBuild = 2,
    kErrPayload = 3,
    kErrHook = 4,
    kErrHost = 5,           // DLL loaded in a process that is not explorer.exe
    kErrSystemDllInUse = 6, // folder windows already use System32\explorerframe.dll
    kErrInternal = 7,
};

enum LogLevel { kLogOff = 0, kLogError = 1, kLogInfo = 2, kLogDebug = 3 };

// ---------------------------------------------------------------------------
// Configuration (config.ini next to efcompatcore.dll)
// ---------------------------------------------------------------------------
struct Config {
    std::vector<std::wstring> frameConsumers;
    bool allowDownload = true;
    std::wstring payloadSource;
    std::wstring downloadUrl;
    std::wstring expectedSha256;
    int logLevel = kLogInfo;
};

// ---------------------------------------------------------------------------
// Architecture / OS version
// ---------------------------------------------------------------------------
const wchar_t* ArchSubdir();                  // "x64" or "ARM64"
const wchar_t* DefaultDownloadUrl();
const wchar_t* DefaultSha256();
bool QueryBuildNumber(DWORD* build);
bool IsSupportedBuild(DWORD* build = nullptr);
bool IsExplorerHost();                         // current image is explorer.exe

// ---------------------------------------------------------------------------
// Paths. Every path is rooted at the folder that contains efcompatcore.dll,
// i.e. <QTTabBar install>\EFCompat.
//
//   <root>\efcompatcore.dll
//   <root>\config.ini
//   <root>\payload\<arch>\explorerframe.dll        (classic copy)
//   <root>\payload\<arch>\<lang>\explorerframe.dll.mui
//   <root>\payload\SystemResources\explorerframe.dll.mun
//   <root>\logs\efcompat-core-<pid>.log
// ---------------------------------------------------------------------------
bool SetRootFromModule(HMODULE module);
bool SetRootDir(const std::wstring& dir);
std::wstring RootDir();
std::wstring PayloadRootDir();
std::wstring PayloadDir();
std::wstring ClassicDllPath();
std::wstring ClassicDllTempPath();
std::wstring ConfigPath();
std::wstring LogDir();
std::wstring ModulePath(HMODULE module);
std::wstring ModuleDir(HMODULE module);

bool EnsureDirectoryTree(const std::wstring& path);
bool FileExists(const std::wstring& path);
bool DirectoryExists(const std::wstring& path);
bool EndsWithNoCase(const std::wstring& text, const wchar_t* suffix);
std::wstring JoinPath(const std::wstring& base, const wchar_t* leaf);
std::wstring JoinPath(const std::wstring& base, const std::wstring& leaf);
std::wstring BaseNameOf(const std::wstring& path);
bool DeleteFileQuiet(const std::wstring& path);
bool RemoveDirectoryTree(const std::wstring& path);

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------
bool LogOpen(const std::wstring& dir, const wchar_t* tag, int level);
void LogClose();
void LogSetLevel(int level);
int LogLevelValue();
void LogWrite(LogLevel level, const wchar_t* fmt, ...);

// ---------------------------------------------------------------------------
// Config helpers
// ---------------------------------------------------------------------------
std::vector<std::wstring> ParseList(const std::wstring& raw);
std::wstring JoinList(const std::vector<std::wstring>& items);
bool LoadConfig(Config& config);
bool SaveFrameConsumers(const std::wstring& configPath, const std::vector<std::wstring>& consumers);

// ---------------------------------------------------------------------------
// Payload (classic explorerframe.dll + resources)
// ---------------------------------------------------------------------------
void CancelPayloadWork();
bool ClassicDllPinned();
bool PinClassicDll(const Config& config, std::wstring* errorMessage);
void UnpinClassicDll();
bool ComputeFileSha256(const std::wstring& path, std::wstring& hex);
bool EnsurePayload(const Config& config, bool allowDownload, const std::wstring& source,
                   std::wstring* errorMessage);

// ---------------------------------------------------------------------------
// Last error message (thread local, used by EfcGetLastMessage)
// ---------------------------------------------------------------------------
void SetLastMessage(const wchar_t* fmt, ...);
const std::wstring& LastMessage();

} // namespace efc
