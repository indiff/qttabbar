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

// Names shared by the commands and the watchdog.
constexpr const wchar_t* kProductName = L"QTTabBar EFCompat";
constexpr const wchar_t* kCoreDllName = L"efcompatcore.dll";
#if defined(_M_ARM64)
constexpr const wchar_t* kPayloadArch = L"ARM64";
#else
constexpr const wchar_t* kPayloadArch = L"x64";
#endif

constexpr const wchar_t* kWatchdogMutexName = L"Global\\QTTabBarEFCompat.Watchdog.v1";
constexpr const wchar_t* kWatchdogStopEventName = L"Global\\QTTabBarEFCompat.Stop.v1";
constexpr const wchar_t* kWatchdogTaskName = L"QTTabBar EFCompat Watchdog";

struct Options {
    std::wstring command;
    bool quiet = false;
    bool gui = false;
    bool noDownload = false;
    bool restart = false;
    bool once = false;
    bool force = false;
    bool startup = false;
    int timeoutSeconds = 30;
    std::wstring consumers;
    std::wstring source;
    std::vector<std::wstring> arguments;
};

// Commands.
int RunInstall(const Options& options);
int RunUninstall(const Options& options);
int RunInject(const Options& options);
int RunWatch(const Options& options);
int RunStatus(const Options& options);
int RunRestart(const Options& options);
int RunGui(bool startupMode = false);
void PrintUsage();

constexpr UINT kGuiOutputMessage = WM_APP + 1;
void SetOutputWindow(HWND window);

// core module (efcompatcore.dll) loaded from the exe folder.
struct CoreModule {
    HMODULE handle = nullptr;
    int (*abiVersion)() = nullptr;
    int (*ensurePayload)(int, const wchar_t*, const wchar_t*) = nullptr;
    int (*initialize)(int) = nullptr;
    int (*uninitialize)() = nullptr;
    int (*payloadReady)() = nullptr;
    int (*verifyPayload)(wchar_t*, int) = nullptr;
    int (*lastMessage)(wchar_t*, int) = nullptr;
    int (*queryStatus)(wchar_t*, int) = nullptr;
};

bool LoadCoreModule(CoreModule& core, std::wstring* error);
void UnloadCoreModule(CoreModule& core);
std::wstring CoreModulePath();

// util.cpp
std::wstring ExePath();
std::wstring ExeDir();
std::wstring JoinPath(const std::wstring& base, const wchar_t* leaf);
std::wstring BaseNameOf(const std::wstring& path);
bool FileExists(const std::wstring& path);
bool EnsureDirectoryTree(const std::wstring& path);
bool RemoveDirectoryTree(const std::wstring& path);
std::wstring FormatWin32Error(DWORD error);
bool IsElevated();
int RelaunchElevated(const std::wstring& parameters);
bool EnablePrivilege(const wchar_t* name);
bool EnableDebugPrivilege();
bool EnsureLogsWritable();
bool ScheduleDeleteOnReboot(const std::wstring& path);
bool RunHidden(const std::wstring& commandLine, DWORD timeoutMs, DWORD* exitCode);
void Out(const std::wstring& text);
void OutLine(const std::wstring& text);
void LogLine(const std::wstring& text);
std::wstring Format(const wchar_t* fmt, ...);

// install.cpp
bool RegisterWatchdogTask(const std::wstring& exePath, std::wstring* error);
bool RemoveWatchdogTask(std::wstring* error);
bool QueryWatchdogTask();
bool StartWatchdog(const std::wstring& exePath, std::wstring* error);
bool StopWatchdog();
bool IsMonitoringEnabled();
bool SetMonitoringEnabled(bool enabled, std::wstring* error);
bool IsStartupEnabled();
bool SetStartupEnabled(bool enabled, std::wstring* error);
bool WriteConsumerSetting(const std::wstring& configPath,
                          const std::vector<std::wstring>& consumers);
bool RestartExplorer(std::wstring* error);

// inject.cpp
std::vector<DWORD> FindExplorerProcesses();
bool IsModuleLoaded(DWORD pid, const std::wstring& moduleName);
bool InjectDll(DWORD pid, const std::wstring& dllPath, std::wstring* error);
int InjectIntoRunningExplorers(bool quiet);
bool WaitAndInject(int timeoutSeconds, bool quiet);
