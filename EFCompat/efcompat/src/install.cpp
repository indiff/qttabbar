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
#include <strsafe.h>

#include <vector>

namespace {

constexpr wchar_t kStartupRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kStartupValueName[] = L"QTTabBar EFCompat";

std::wstring LastCoreMessage(CoreModule& core) {
    wchar_t buffer[1024];
    buffer[0] = L'\0';
    if (core.lastMessage)
        core.lastMessage(buffer, ARRAYSIZE(buffer));
    return std::wstring(buffer);
}

std::vector<std::wstring> ParseConsumerList(const std::wstring& value) {
    std::vector<std::wstring> items;
    size_t cursor = 0;
    while (cursor < value.size()) {
        while (cursor < value.size()) {
            wchar_t ch = value[cursor];
            if (ch == L';' || ch == L',' || ch == L' ' || ch == L'\t')
                ++cursor;
            else
                break;
        }
        size_t begin = cursor;
        while (cursor < value.size() && value[cursor] != L';' && value[cursor] != L',')
            ++cursor;

        std::wstring item = value.substr(begin, cursor - begin);
        while (!item.empty() && (item.back() == L' ' || item.back() == L'\t'))
            item.pop_back();
        if (!item.empty())
            items.push_back(item);
    }
    return items;
}

} // namespace

bool IsStartupEnabled() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;

    DWORD type = 0;
    DWORD size = 0;
    LONG result = RegQueryValueExW(key, kStartupValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(key);
    return result == ERROR_SUCCESS && type == REG_SZ && size >= sizeof(wchar_t);
}

bool SetStartupEnabled(bool enabled, std::wstring* error) {
    HKEY key = nullptr;
    LONG result = ERROR_SUCCESS;
    if (enabled) {
        DWORD disposition = 0;
        result = RegCreateKeyExW(HKEY_CURRENT_USER, kStartupRunKey, 0, nullptr, 0,
                                 KEY_SET_VALUE, nullptr, &key, &disposition);
        if (result == ERROR_SUCCESS) {
            std::wstring command = L"\"" + ExePath() + L"\" gui /startup";
            result = RegSetValueExW(key, kStartupValueName, 0, REG_SZ,
                                    reinterpret_cast<const BYTE*>(command.c_str()),
                                    static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
        }
    } else {
        result = RegOpenKeyExW(HKEY_CURRENT_USER, kStartupRunKey, 0, KEY_SET_VALUE, &key);
        if (result == ERROR_FILE_NOT_FOUND)
            return true;
        if (result == ERROR_SUCCESS) {
            result = RegDeleteValueW(key, kStartupValueName);
            if (result == ERROR_FILE_NOT_FOUND)
                result = ERROR_SUCCESS;
        }
    }

    if (key)
        RegCloseKey(key);
    if (result != ERROR_SUCCESS) {
        if (error)
            *error = L"could not update the Windows startup entry: " + FormatWin32Error(result);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Core module
// ---------------------------------------------------------------------------
std::wstring CoreModulePath() {
    return JoinPath(ExeDir(), kCoreDllName);
}

bool LoadCoreModule(CoreModule& core, std::wstring* error) {
    core = CoreModule{};
    std::wstring path = CoreModulePath();
    if (!FileExists(path)) {
        if (error)
            *error = L"missing " + path;
        return false;
    }

    core.handle = LoadLibraryW(path.c_str());
    if (!core.handle) {
        if (error)
            *error = L"LoadLibraryW failed: " + FormatWin32Error(GetLastError());
        return false;
    }

    core.abiVersion = reinterpret_cast<int (*)()>(
        GetProcAddress(core.handle, "EfcAbiVersion"));
    core.ensurePayload = reinterpret_cast<int (*)(int, const wchar_t*, const wchar_t*)>(
        GetProcAddress(core.handle, "EfcEnsurePayload"));
    core.initialize = reinterpret_cast<int (*)(int)>(
        GetProcAddress(core.handle, "EfcInitialize"));
    core.uninitialize = reinterpret_cast<int (*)()>(
        GetProcAddress(core.handle, "EfcUninitialize"));
    core.payloadReady = reinterpret_cast<int (*)()>(
        GetProcAddress(core.handle, "EfcPayloadReady"));
    core.verifyPayload = reinterpret_cast<int (*)(wchar_t*, int)>(
        GetProcAddress(core.handle, "EfcVerifyPayload"));
    core.lastMessage = reinterpret_cast<int (*)(wchar_t*, int)>(
        GetProcAddress(core.handle, "EfcGetLastMessage"));
    core.queryStatus = reinterpret_cast<int (*)(wchar_t*, int)>(
        GetProcAddress(core.handle, "EfcQueryStatus"));

    if (!core.abiVersion || !core.ensurePayload || !core.lastMessage || !core.queryStatus) {
        if (error)
            *error = L"efcompatcore.dll does not export the expected ABI";
        UnloadCoreModule(core);
        return false;
    }

    if (core.abiVersion() != 3) {
        if (error)
            *error = Format(L"efcompatcore.dll ABI %d, expected 3", core.abiVersion());
        UnloadCoreModule(core);
        return false;
    }
    return true;
}

void UnloadCoreModule(CoreModule& core) {
    if (core.handle) {
        FreeLibrary(core.handle);
        core.handle = nullptr;
    }
}

// ---------------------------------------------------------------------------
// Watchdog task / process
// ---------------------------------------------------------------------------
bool RegisterWatchdogTask(const std::wstring& exePath, std::wstring* error) {
    // schtasks stores the action verbatim, so the exe path keeps its quotes and
    // they are escaped for the schtasks command line.
    std::wstring action = L"\\\"" + exePath + L"\\\" watch /quiet";
    std::wstring command =
        L"schtasks.exe /Create /F /TN \"" + std::wstring(kWatchdogTaskName) + L"\" "
        L"/SC ONLOGON /RU SYSTEM /RL HIGHEST /TR \"" + action + L"\"";

    DWORD exitCode = static_cast<DWORD>(-1);
    if (!RunHidden(command, 30000, &exitCode) || exitCode != 0) {
        if (error)
            *error = Format(L"schtasks /Create failed (exit %lu): %s", exitCode,
                            command.c_str());
        return false;
    }
    LogLine(L"Registered the logon watchdog task: " + std::wstring(kWatchdogTaskName));
    return true;
}

bool RemoveWatchdogTask(std::wstring* error) {
    std::wstring command = L"schtasks.exe /Delete /F /TN \"" +
                           std::wstring(kWatchdogTaskName) + L"\"";
    DWORD exitCode = static_cast<DWORD>(-1);
    if (!RunHidden(command, 30000, &exitCode) || exitCode != 0) {
        if (error)
            *error = Format(L"schtasks /Delete failed (exit %lu)", exitCode);
        return false;
    }
    LogLine(L"Removed the logon watchdog task");
    return true;
}

bool QueryWatchdogTask() {
    std::wstring command = L"schtasks.exe /Query /TN \"" +
                           std::wstring(kWatchdogTaskName) + L"\"";
    DWORD exitCode = static_cast<DWORD>(-1);
    return RunHidden(command, 20000, &exitCode) && exitCode == 0;
}

bool IsMonitoringEnabled() {
    std::wstring configPath = JoinPath(ExeDir(), L"config.ini");
    return GetPrivateProfileIntW(L"General", L"MonitorNewExplorer", 1,
                                 configPath.c_str()) != 0;
}

bool SetMonitoringEnabled(bool enabled, std::wstring* error) {
    std::wstring configPath = JoinPath(ExeDir(), L"config.ini");
    if (!WritePrivateProfileStringW(L"General", L"MonitorNewExplorer",
                                    enabled ? L"1" : L"0", configPath.c_str())) {
        if (error)
            *error = L"could not save the Explorer monitoring setting: " +
                     FormatWin32Error(GetLastError());
        return false;
    }

    if (enabled) {
        if (!RegisterWatchdogTask(ExePath(), error) || !StartWatchdog(ExePath(), error))
            return false;
    } else {
        if (!StopWatchdog()) {
            if (error)
                *error = L"could not stop the Explorer watchdog";
            return false;
        }
        if (QueryWatchdogTask() && !RemoveWatchdogTask(error))
            return false;
    }
    return true;
}

bool StartWatchdog(const std::wstring& exePath, std::wstring* error) {
    std::wstring commandLine = L"\"" + exePath + L"\" watch /quiet";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exePath.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        if (error)
            *error = L"cannot start the watchdog: " + FormatWin32Error(GetLastError());
        return false;
    }

    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    LogLine(L"Watchdog started");
    return true;
}

bool StopWatchdog() {
    HANDLE stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, kWatchdogStopEventName);
    if (stop) {
        SetEvent(stop);
        CloseHandle(stop);
    }

    // Give the watchdog a moment to exit on its own, then fall back to the pid
    // recorded when it started.
    Sleep(800);

    std::wstring pidPath = JoinPath(JoinPath(ExeDir(), L"logs"), L"watchdog.pid");
    HANDLE pidFile = CreateFileW(pidPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (pidFile == INVALID_HANDLE_VALUE)
        return true;

    char text[32]{};
    DWORD read = 0;
    ReadFile(pidFile, text, sizeof(text) - 1, &read, nullptr);
    CloseHandle(pidFile);

    DWORD pid = static_cast<DWORD>(strtoul(text, nullptr, 10));
    DeleteFileW(pidPath.c_str());
    if (pid == 0 || pid == GetCurrentProcessId())
        return true;

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE,
                                 FALSE, pid);
    if (!process)
        return true;

    wchar_t imagePath[MAX_PATH];
    DWORD imageLength = ARRAYSIZE(imagePath);
    if (QueryFullProcessImageNameW(process, 0, imagePath, &imageLength) &&
        _wcsicmp(BaseNameOf(imagePath).c_str(), L"efcompat.exe") == 0) {
        TerminateProcess(process, 0);
        LogLine(Format(L"Terminated the leftover watchdog (pid %lu)", pid));
    }
    CloseHandle(process);
    return true;
}

// ---------------------------------------------------------------------------
// install / uninstall
// ---------------------------------------------------------------------------
bool WriteConsumerSetting(const std::wstring& configPath,
                          const std::vector<std::wstring>& consumers) {
    if (consumers.empty())
        return false;

    std::wstring joined;
    for (size_t i = 0; i < consumers.size(); ++i) {
        if (i)
            joined.push_back(L';');
        joined.append(consumers[i]);
    }

    EnsureDirectoryTree(ExeDir());
    return WritePrivateProfileStringW(L"General", L"FrameConsumers", joined.c_str(),
                                      configPath.c_str()) != FALSE;
}

int RunInstall(const Options& options) {
    auto reportFailure = [&](const std::wstring& message) {
        if (options.gui) {
            MessageBoxW(nullptr, message.c_str(), kProductName,
                        MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
        } else {
            OutLine(message);
        }
    };

    if (!IsElevated()) {
        reportFailure(L"install requires administrator rights.");
        return 5;
    }

    std::wstring root = ExeDir();
    std::wstring error;
    CoreModule core;
    if (!LoadCoreModule(core, &error)) {
        reportFailure(L"Cannot load the hook DLL: " + error);
        return 4;
    }

    bool installHealthy = true;
    if (!options.consumers.empty()) {
        std::wstring configPath = JoinPath(root, L"config.ini");
        std::vector<std::wstring> consumers = ParseConsumerList(options.consumers);
        if (!WriteConsumerSetting(configPath, consumers)) {
            installHealthy = false;
            OutLine(L"Warning: cannot write the FrameConsumers setting to " + configPath);
        } else if (!options.quiet)
            OutLine(L"Frame consumers: " + options.consumers);
    }

    int result = core.ensurePayload(options.noDownload ? 0 : 1,
                                    options.source.empty() ? nullptr : options.source.c_str(),
                                    root.c_str());
    if (result != 0) {
        std::wstring message = Format(L"Payload deployment failed (%d): %s", result,
                                      LastCoreMessage(core).c_str());
        reportFailure(message);
        UnloadCoreModule(core);
        return result;
    }
    if (!options.quiet) {
        OutLine(L"Classic payload ready: " + JoinPath(JoinPath(root, L"payload"),
                                                       L"explorerframe.dll"));
    }

    if (!EnsureLogsWritable()) {
        installHealthy = false;
        LogLine(L"Warning: cannot grant write access to the logs folder");
    }

    std::wstring exePath = ExePath();

    // The enabled setting controls both the logon task and the current watchdog.
    bool monitoringEnabled = IsMonitoringEnabled();
    bool taskRegistered = true;
    bool watchdogStarted = true;
    if (monitoringEnabled) {
        taskRegistered = RegisterWatchdogTask(exePath, &error);
        if (!taskRegistered) {
            installHealthy = false;
            LogLine(L"Warning: " + error);
            if (!options.quiet && !options.gui)
                OutLine(L"Warning: the logon watchdog task could not be registered: " + error);
        }

        error.clear();
        watchdogStarted = StartWatchdog(exePath, &error);
        if (!watchdogStarted) {
            installHealthy = false;
            LogLine(L"Warning: " + error);
            if (!options.quiet && !options.gui)
                OutLine(L"Warning: " + error);
        }
    } else {
        StopWatchdog();
        taskRegistered = !QueryWatchdogTask() || RemoveWatchdogTask(&error);
        if (!taskRegistered) {
            installHealthy = false;
            LogLine(L"Warning: " + error);
        }
    }

    if (options.gui && !FindExplorerProcesses().empty())
        WaitAndInject(10, true);

    int patched = InjectIntoRunningExplorers(options.quiet || options.gui);
    if (!options.quiet && !options.gui && patched == 0) {
        OutLine(L"Existing explorer.exe processes were not patched.");
        if (monitoringEnabled)
            OutLine(L"The next Explorer start is patched automatically.");
        OutLine(L"Restart Explorer to make the classic frame take effect now.");
    }

    if (options.restart && !RestartExplorer(&error)) {
        installHealthy = false;
        OutLine(L"Explorer restart failed: " + error);
    }

    int explorerCount = 0;
    int loadedCount = 0;
    for (DWORD pid : FindExplorerProcesses()) {
        ++explorerCount;
        if (IsModuleLoaded(pid, kCoreDllName))
            ++loadedCount;
    }

    bool taskAvailable = taskRegistered && QueryWatchdogTask();
    if ((monitoringEnabled && !taskAvailable) || (explorerCount > 0 && loadedCount == 0))
        installHealthy = false;
    if (options.gui) {
        std::wstring status;
        if (explorerCount == 0) {
            status = monitoringEnabled
                ? L"Injection status: no Explorer process is running; the watchdog will patch it when it starts."
                : L"Injection status: no Explorer process is running; automatic monitoring is disabled.";
        } else {
            status = Format(L"Injection status: %d of %d running Explorer process(es) loaded EFCompat.",
                            loadedCount, explorerCount);
        }
        if (loadedCount > 0) {
            status += L"\n\nEFCompat installation completed. Please restart your computer to finish applying the change.";
        } else {
            status += L"\n\nEFCompat files were installed, but injection has not been confirmed. "
                      L"Check the EFCompat log files and restart your computer after resolving the issue.";
        }
        if (monitoringEnabled && (!taskAvailable || !watchdogStarted))
            status += L"\n\nWarning: the automatic logon watchdog is not fully available.";
        MessageBoxW(nullptr, status.c_str(), kProductName,
                    MB_OK | (loadedCount > 0 ? MB_ICONINFORMATION : MB_ICONWARNING) |
                        MB_SETFOREGROUND);
    } else if (!options.quiet) {
        OutLine(L"");
        OutLine(L"QTTabBar EFCompat installed.");
        OutLine(L"  storage : " + root);
        OutLine(L"  task    : " + std::wstring(kWatchdogTaskName) +
                (taskAvailable ? L" (registered)" : L" (missing)"));
    }
    UnloadCoreModule(core);
    return installHealthy ? 0 : 1;
}

int RunUninstall(const Options& options) {
    if (!IsElevated()) {
        OutLine(L"uninstall requires administrator rights.");
        return 5;
    }

    bool healthy = StopWatchdog();

    std::wstring error;
    if (!SetStartupEnabled(false, &error)) {
        healthy = false;
        LogLine(L"Warning: " + error);
        if (!options.quiet)
            OutLine(L"Warning: " + error);
    }
    if (!RemoveWatchdogTask(&error)) {
        healthy = false;
        LogLine(L"Warning: " + error);
    }

    std::wstring payload = JoinPath(ExeDir(), L"payload");
    bool payloadRemoved = RemoveDirectoryTree(payload);
    std::wstring classic = JoinPath(JoinPath(payload, kPayloadArch), L"explorerframe.dll");
    bool classicDeleteScheduled = false;
    if (FileExists(classic)) {
        classicDeleteScheduled = ScheduleDeleteOnReboot(classic);
        if (!classicDeleteScheduled) {
            healthy = false;
            LogLine(L"Warning: cannot delete the mapped classic DLL: " + classic);
        } else if (!options.quiet) {
            OutLine(L"The mapped classic DLL is scheduled for deletion at reboot.");
        }
    }
    if (!payloadRemoved && !classicDeleteScheduled) {
        healthy = false;
        OutLine(L"Warning: the EFCompat payload directory could not be completely removed.");
    }

    if (!RemoveDirectoryTree(JoinPath(ExeDir(), L"logs"))) {
        healthy = false;
        OutLine(L"Warning: the EFCompat logs directory could not be removed.");
    }

    if (!options.quiet) {
        OutLine(L"QTTabBar EFCompat removed (payload, logs and watchdog).");
        OutLine(L"Restart Explorer (or reboot) to unload the patch from running processes.");
    }
    return healthy ? 0 : 1;
}
