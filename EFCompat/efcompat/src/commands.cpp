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

#include <stdlib.h>
#include <string.h>
#include <strsafe.h>
#include <tlhelp32.h>
#include <userenv.h>
#include <wtsapi32.h>

#include <map>
#include <vector>

namespace {

std::wstring WatchdogPidPath() {
    return JoinPath(JoinPath(ExeDir(), L"logs"), L"watchdog.pid");
}

void WriteWatchdogPid() {
    EnsureDirectoryTree(JoinPath(ExeDir(), L"logs"));
    std::wstring path = WatchdogPidPath();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    char text[32];
    StringCchPrintfA(text, ARRAYSIZE(text), "%lu", GetCurrentProcessId());
    DWORD written = 0;
    WriteFile(file, text, static_cast<DWORD>(strlen(text)), &written, nullptr);
    CloseHandle(file);
}

std::vector<DWORD> ExplorersInSession(DWORD sessionId) {
    std::vector<DWORD> result;
    for (DWORD pid : FindExplorerProcesses()) {
        DWORD owner = 0;
        if (ProcessIdToSessionId(pid, &owner) && owner == sessionId)
            result.push_back(pid);
    }
    return result;
}

bool LaunchExplorerWithToken(HANDLE token, std::wstring* error) {
    wchar_t windowsDir[MAX_PATH];
    if (!GetSystemWindowsDirectoryW(windowsDir, ARRAYSIZE(windowsDir))) {
        if (error)
            *error = L"GetSystemWindowsDirectoryW failed";
        return false;
    }
    std::wstring explorerPath = JoinPath(std::wstring(windowsDir), L"explorer.exe");

    void* environment = nullptr;
    CreateEnvironmentBlock(&environment, token, FALSE);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_SHOWNORMAL;
    PROCESS_INFORMATION process{};

    bool started = CreateProcessAsUserW(token, explorerPath.c_str(), nullptr, nullptr, nullptr,
                                        FALSE, CREATE_UNICODE_ENVIRONMENT,
                                        environment, nullptr, &startup, &process) != FALSE;

    if (!started) {
        // Fallback for tokens that cannot be assigned as primary.
        started = CreateProcessWithTokenW(token, LOGON_WITH_PROFILE, explorerPath.c_str(),
                                          nullptr, CREATE_UNICODE_ENVIRONMENT, environment,
                                          nullptr, &startup, &process) != FALSE;
        if (!started && error)
            *error = L"cannot start explorer.exe: " + FormatWin32Error(GetLastError());
    }

    if (environment)
        DestroyEnvironmentBlock(environment);

    if (started) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    return started;
}

} // namespace

// ---------------------------------------------------------------------------
// inject
// ---------------------------------------------------------------------------
int RunInject(const Options& options) {
    if (!FileExists(CoreModulePath())) {
        OutLine(L"Hook DLL is missing: " + CoreModulePath());
        return 4;
    }
    std::vector<DWORD> explorers = FindExplorerProcesses();
    if (explorers.empty()) {
        OutLine(L"No running explorer.exe.");
        return 1;
    }

    bool anyLoaded = false;
    for (DWORD pid : explorers)
        anyLoaded = anyLoaded || IsModuleLoaded(pid, kCoreDllName);

    int patched = InjectIntoRunningExplorers(options.quiet);
    return (patched > 0 || anyLoaded) ? 0 : 1;
}

// ---------------------------------------------------------------------------
// watch
// ---------------------------------------------------------------------------
int RunWatch(const Options& options) {
    std::wstring dllPath = CoreModulePath();
    if (!FileExists(dllPath)) {
        LogLine(L"watchdog: hook DLL is missing: " + dllPath);
        return 4;
    }

    HANDLE mutex = CreateMutexW(nullptr, FALSE, kWatchdogMutexName);
    bool ownsMutex = mutex && GetLastError() != ERROR_ALREADY_EXISTS;
    if (!mutex) {
        mutex = CreateMutexW(nullptr, FALSE, L"Local\\QTTabBarEFCompat.Watchdog.v1");
        ownsMutex = mutex && GetLastError() != ERROR_ALREADY_EXISTS;
    }

    if (!ownsMutex) {
        if (mutex) {
            CloseHandle(mutex);
            if (!options.quiet)
                OutLine(L"The watchdog is already running.");
            return 0;
        }
        // Could not create either mutex: keep watching without single-instance
        // protection instead of failing silently.
        LogLine(L"watchdog: running without a single-instance mutex");
    }

    HANDLE stopEvent = CreateEventW(nullptr, TRUE, FALSE, kWatchdogStopEventName);
    if (!stopEvent)
        stopEvent = CreateEventW(nullptr, TRUE, FALSE, L"Local\\QTTabBarEFCompat.Stop.v1");

    WriteWatchdogPid();
    LogLine(L"watchdog started");

    if (options.once) {
        bool patched = WaitAndInject(options.timeoutSeconds, options.quiet);
        DeleteFileW(WatchdogPidPath().c_str());
        if (stopEvent)
            CloseHandle(stopEvent);
        if (mutex)
            CloseHandle(mutex);
        return patched ? 0 : 1;
    }

    struct WatchdogProcessState {
        int attempts = 0; // -1: patched, >0: failed attempts
        HANDLE process = nullptr;
    };
    std::map<DWORD, WatchdogProcessState> attempts;
    bool running = true;
    while (running) {
        DWORD wait = stopEvent ? WaitForSingleObject(stopEvent, 100) : (Sleep(100), WAIT_TIMEOUT);
        if (wait != WAIT_TIMEOUT) {
            running = false;
            break;
        }

        std::vector<DWORD> explorers = FindExplorerProcesses();
        std::map<DWORD, WatchdogProcessState> next;

        for (DWORD pid : explorers) {
            WatchdogProcessState state;
            auto it = attempts.find(pid);
            if (it != attempts.end()) {
                state = it->second;
                it->second.process = nullptr;
            }

            if (state.process && WaitForSingleObject(state.process, 0) == WAIT_OBJECT_0) {
                CloseHandle(state.process);
                state = WatchdogProcessState{};
            }
            if (!state.process)
                state.process = OpenProcess(SYNCHRONIZE, FALSE, pid);

            // A successful injection (or three failed attempts) is terminal for
            // this process. Do not repeatedly snapshot its full module list.
            if (state.attempts < 0 || state.attempts >= 3) {
                next.emplace(pid, state);
                continue;
            }

            std::wstring error;
            if (InjectDll(pid, dllPath, &error)) {
                state.attempts = -1;
                LogLine(Format(L"watchdog: patched explorer.exe pid=%lu", pid));
            } else if (error == L"already loaded") {
                state.attempts = -1;
            } else {
                ++state.attempts;
                LogLine(Format(L"watchdog: pid=%lu not patched yet: %s", pid, error.c_str()));
            }
            next.emplace(pid, state);
        }
        attempts.swap(next);
        for (const auto& entry : next) {
            if (entry.second.process)
                CloseHandle(entry.second.process);
        }
    }
    for (const auto& entry : attempts) {
        if (entry.second.process)
            CloseHandle(entry.second.process);
    }

    DeleteFileW(WatchdogPidPath().c_str());
    LogLine(L"watchdog stopped");
    if (stopEvent)
        CloseHandle(stopEvent);
    if (mutex)
        CloseHandle(mutex);
    return 0;
}

// ---------------------------------------------------------------------------
// status
// ---------------------------------------------------------------------------
int RunStatus(const Options& options) {
    (void)options;

    OutLine(L"QTTabBar EFCompat status");

    CoreModule core;
    std::wstring error;
    bool healthy = true;
    if (!LoadCoreModule(core, &error)) {
        OutLine(L"  core      : unavailable (" + error + L")");
        healthy = false;
    } else {
        wchar_t status[1024];
        status[0] = L'\0';
        core.queryStatus(status, ARRAYSIZE(status));

        std::wstring text(status);
        size_t start = 0;
        while (start < text.size()) {
            size_t end = text.find(L'\n', start);
            std::wstring line = text.substr(start, end == std::wstring::npos
                                                       ? std::wstring::npos
                                                       : end - start);
            if (!line.empty())
                OutLine(L"  " + line);
            if (end == std::wstring::npos)
                break;
            start = end + 1;
        }

        wchar_t hash[80];
        hash[0] = L'\0';
        int verify = core.verifyPayload ? core.verifyPayload(hash, ARRAYSIZE(hash)) : -1;
        OutLine(L"  verify    : " + std::wstring(verify == 0 ? L"ok" : L"FAILED") +
                (hash[0] ? L" (" + std::wstring(hash) + L")" : L""));
        if (verify != 0)
            healthy = false;
        UnloadCoreModule(core);
    }

    bool monitoringEnabled = IsMonitoringEnabled();
    bool taskAvailable = QueryWatchdogTask();
    OutLine(L"  monitoring: " + std::wstring(monitoringEnabled ? L"enabled" : L"disabled"));
    OutLine(L"  logon task: " + std::wstring(taskAvailable ? L"registered" : L"missing"));
    if (monitoringEnabled && !taskAvailable)
        healthy = false;

    std::vector<DWORD> explorers = FindExplorerProcesses();
    if (explorers.empty()) {
        OutLine(L"  explorer  : none running");
    }
    for (DWORD pid : explorers) {
        DWORD session = 0;
        ProcessIdToSessionId(pid, &session);
        bool patched = IsModuleLoaded(pid, kCoreDllName);
        OutLine(Format(L"  explorer  : pid %lu (session %lu) %s", pid, session,
                       patched ? L"patched" : L"not patched"));
        if (!patched)
            healthy = false;
    }
    return healthy ? 0 : 1;
}

// ---------------------------------------------------------------------------
// restart
// ---------------------------------------------------------------------------
bool RestartExplorer(std::wstring* error) {
    EnableDebugPrivilege();
    EnablePrivilege(SE_ASSIGNPRIMARYTOKEN_NAME);
    EnablePrivilege(SE_INCREASE_QUOTA_NAME);
    EnablePrivilege(SE_IMPERSONATE_NAME);

    DWORD consoleSession = WTSGetActiveConsoleSessionId();
    std::vector<DWORD> candidates = FindExplorerProcesses();
    DWORD targetPid = 0;

    for (DWORD pid : candidates) {
        DWORD session = 0;
        if (ProcessIdToSessionId(pid, &session) && session == consoleSession) {
            targetPid = pid;
            break;
        }
    }
    if (targetPid == 0 && !candidates.empty())
        targetPid = candidates.front();

    if (targetPid == 0) {
        if (error)
            *error = L"no explorer.exe is running";
        return false;
    }

    HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_TERMINATE, FALSE, targetPid);
    if (!process) {
        if (error)
            *error = L"OpenProcess failed: " + FormatWin32Error(GetLastError());
        return false;
    }

    // Duplicate the token first: after the process is gone it is too late.
    HANDLE token = nullptr;
    HANDLE primary = nullptr;
    if (OpenProcessToken(process, TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY, &token)) {
        DuplicateTokenEx(token, MAXIMUM_ALLOWED, nullptr, SecurityImpersonation, TokenPrimary,
                         &primary);
    }

    if (!TerminateProcess(process, 0)) {
        if (error)
            *error = L"TerminateProcess failed: " + FormatWin32Error(GetLastError());
        WaitForSingleObject(process, 5000);
        CloseHandle(process);
        if (primary)
            CloseHandle(primary);
        if (token)
            CloseHandle(token);
        return false;
    }

    WaitForSingleObject(process, 5000);
    CloseHandle(process);

    // AutoRestartShell usually brings Explorer back within a second or two.
    bool restarted = false;
    DWORD deadline = GetTickCount() + 5000;
    while (GetTickCount() < deadline) {
        if (!ExplorersInSession(consoleSession).empty()) {
            restarted = true;
            break;
        }
        Sleep(150);
    }

    if (!restarted && primary) {
        std::wstring launchError;
        restarted = LaunchExplorerWithToken(primary, &launchError);
        if (!restarted && error)
            *error = launchError;
    }

    if (primary)
        CloseHandle(primary);
    if (token)
        CloseHandle(token);

    if (restarted) {
        // Patch the new process as soon as the loader has it.
        WaitAndInject(10, true);
        LogLine(L"explorer.exe restarted");
    }
    return restarted;
}

int RunRestart(const Options& options) {
    if (!IsElevated()) {
        OutLine(L"restart requires administrator rights.");
        return 5;
    }

    std::wstring error;
    bool restarted = RestartExplorer(&error);
    if (!options.quiet) {
        OutLine(restarted ? L"Explorer restarted."
                          : L"Explorer could not be restarted: " + error);
    }
    return restarted ? 0 : 1;
}

// ---------------------------------------------------------------------------
// usage
// ---------------------------------------------------------------------------
void PrintUsage() {
    OutLine(L"QTTabBar EFCompat - classic Explorerframe.dll loader for Windows 11 24H2+");
    OutLine(L"");
    OutLine(L"Usage: efcompat.exe <command> [options]");
    OutLine(L"");
    OutLine(L"  install     Deploy the classic payload, register the logon watchdog,");
    OutLine(L"              patch the running explorer.exe processes.");
    OutLine(L"  uninstall   Stop the watchdog, delete the payload and its logs.");
    OutLine(L"  inject      Patch the running explorer.exe processes once.");
    OutLine(L"  watch       Stay resident and patch every new explorer.exe process.");
    OutLine(L"  status      Show payload, watchdog and per-process patch state.");
    OutLine(L"  restart     Restart explorer.exe so the patch takes effect.");
    OutLine(L"  gui         Open the interactive control panel.");
    OutLine(L"              Running efcompat.exe without arguments opens this panel.");
    OutLine(L"  help        Show this text.");
    OutLine(L"");
    OutLine(L"Options:");
    OutLine(L"  /quiet              No console output.");
    OutLine(L"  /gui                Show an installation status dialog.");
    OutLine(L"  /no-download        Require the payload to be present locally.");
    OutLine(L"  /restart            Restart Explorer at the end of install.");
    OutLine(L"  /once               watch: check once and exit.");
    OutLine(L"  /timeout:<seconds>  watch /once: how long to wait for explorer (default 30).");
    OutLine(L"  /consumers:<list>   Semicolon separated module names for the redirect,");
    OutLine(L"                      e.g. MToolExtend.dll;FluentContextMenu.dll");
    OutLine(L"  /source:<file>      Use a local classic explorerframe.dll instead of");
    OutLine(L"                      downloading it from the symbol server.");
    OutLine(L"  /force              Reserved.");
}
