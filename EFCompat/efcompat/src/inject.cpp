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

#include <strsafe.h>
#include <tlhelp32.h>

#include <map>
#include <vector>

namespace {

std::vector<DWORD> FindExplorerProcessesInSession(DWORD sessionId, bool filterSession) {
    std::vector<DWORD> result;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return result;

    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, L"explorer.exe") != 0)
                continue;
            if (entry.th32ProcessID == GetCurrentProcessId())
                continue;

            if (filterSession) {
                DWORD ownerSession = 0;
                if (!ProcessIdToSessionId(entry.th32ProcessID, &ownerSession) ||
                    ownerSession != sessionId) {
                    continue;
                }
            }
            result.push_back(entry.th32ProcessID);
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return result;
}

bool ResolveRemoteProcedure(DWORD pid, const void* localProcedure,
                            void** remoteProcedure, std::wstring* error) {
    *remoteProcedure = nullptr;

    HMODULE localModule = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(localProcedure), &localModule) ||
        !localModule) {
        *error = L"cannot resolve the module that owns the local procedure";
        return false;
    }

    wchar_t localPath[MAX_PATH];
    if (!GetModuleFileNameW(localModule, localPath, ARRAYSIZE(localPath))) {
        *error = L"cannot resolve the module file name";
        return false;
    }
    std::wstring moduleName = BaseNameOf(localPath);

    void* remoteBase = nullptr;
    MODULEENTRY32W module{};
    module.dwSize = sizeof(module);
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) {
        *error = L"cannot snapshot the target modules: " + FormatWin32Error(GetLastError());
        return false;
    }
    if (Module32FirstW(snapshot, &module)) {
        do {
            if (_wcsicmp(module.szModule, moduleName.c_str()) == 0) {
                remoteBase = module.modBaseAddr;
                break;
            }
        } while (Module32NextW(snapshot, &module));
    }
    CloseHandle(snapshot);

    if (!remoteBase) {
        *error = L"target does not have " + moduleName + L" loaded";
        return false;
    }

    const size_t offset = reinterpret_cast<const BYTE*>(localProcedure) -
                          reinterpret_cast<const BYTE*>(localModule);
    *remoteProcedure = reinterpret_cast<BYTE*>(remoteBase) + offset;
    return true;
}

} // namespace

std::vector<DWORD> FindExplorerProcesses() {
    return FindExplorerProcessesInSession(0, false);
}

bool IsModuleLoaded(DWORD pid, const std::wstring& moduleName) {
    bool loaded = false;
    MODULEENTRY32W module{};
    module.dwSize = sizeof(module);
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;

    if (Module32FirstW(snapshot, &module)) {
        do {
            if (_wcsicmp(module.szModule, moduleName.c_str()) == 0) {
                loaded = true;
                break;
            }
        } while (Module32NextW(snapshot, &module));
    }
    CloseHandle(snapshot);
    return loaded;
}

bool InjectDll(DWORD pid, const std::wstring& dllPath, std::wstring* error) {
    EnableDebugPrivilege();

    if (IsModuleLoaded(pid, BaseNameOf(dllPath))) {
        *error = L"already loaded";
        return false;
    }

    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION |
                                     PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION,
                                 FALSE, pid);
    if (!process) {
        *error = L"OpenProcess failed: " + FormatWin32Error(GetLastError());
        return false;
    }

    BOOL wow64 = FALSE;
    if (IsWow64Process(process, &wow64) && wow64) {
        *error = L"target is a 32-bit process, the hook DLL is 64-bit";
        CloseHandle(process);
        return false;
    }

    // Resolve LoadLibraryW exactly where the target maps it, so the call
    // survives ASLR differences between the two processes.
    void* localLoadLibraryW =
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
    if (!localLoadLibraryW) {
        *error = L"cannot resolve kernel32!LoadLibraryW";
        CloseHandle(process);
        return false;
    }

    void* remoteLoadLibraryW = nullptr;
    if (!ResolveRemoteProcedure(pid, localLoadLibraryW, &remoteLoadLibraryW, error)) {
        CloseHandle(process);
        return false;
    }

    const size_t bytes = (dllPath.size() + 1) * sizeof(wchar_t);
    void* remoteMemory = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE,
                                        PAGE_READWRITE);
    if (!remoteMemory) {
        *error = L"VirtualAllocEx failed: " + FormatWin32Error(GetLastError());
        CloseHandle(process);
        return false;
    }

    bool ok = false;
    if (!WriteProcessMemory(process, remoteMemory, dllPath.c_str(), bytes, nullptr)) {
        *error = L"WriteProcessMemory failed: " + FormatWin32Error(GetLastError());
    } else {
        HANDLE thread = CreateRemoteThread(
            process, nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(remoteLoadLibraryW),
            remoteMemory, 0, nullptr);
        if (!thread) {
            *error = L"CreateRemoteThread failed: " + FormatWin32Error(GetLastError());
        } else {
            DWORD wait = WaitForSingleObject(thread, 15000);
            DWORD exitCode = 0;
            GetExitCodeThread(thread, &exitCode);
            CloseHandle(thread);

            if (wait != WAIT_OBJECT_0) {
                *error = L"the remote thread did not finish in time";
            } else if (exitCode == 0) {
                *error = L"LoadLibraryW failed inside the target process";
            } else {
                ok = true;
            }
        }
    }

    VirtualFreeEx(process, remoteMemory, 0, MEM_RELEASE);
    CloseHandle(process);

    if (!ok)
        return false;

    // The module is loaded synchronously by LoadLibraryW, but give the loader
    // a moment before declaring failure.
    for (int attempt = 0; attempt < 10; ++attempt) {
        if (IsModuleLoaded(pid, BaseNameOf(dllPath)))
            return true;
        Sleep(50);
    }

    *error = L"the DLL is not visible in the target module list";
    return false;
}

int InjectIntoRunningExplorers(bool quiet) {
    std::wstring dllPath = CoreModulePath();
    if (!FileExists(dllPath)) {
        if (!quiet)
            OutLine(L"Hook DLL is missing: " + dllPath);
        return 0;
    }

    int injected = 0;
    for (DWORD pid : FindExplorerProcesses()) {
        if (IsModuleLoaded(pid, kCoreDllName)) {
            if (!quiet)
                OutLine(Format(L"explorer.exe (pid %lu) is already patched", pid));
            continue;
        }

        std::wstring error;
        if (InjectDll(pid, dllPath, &error)) {
            ++injected;
            if (!quiet)
                OutLine(Format(L"Patched explorer.exe (pid %lu)", pid));
            LogLine(Format(L"injected efcompatcore.dll into explorer.exe pid=%lu", pid));
        } else {
            if (!quiet)
                OutLine(Format(L"Cannot patch explorer.exe (pid %lu): %s", pid, error.c_str()));
            LogLine(Format(L"injection failed: pid=%lu %s", pid, error.c_str()));
        }
    }

    if (!quiet && injected == 0)
        OutLine(L"No new explorer.exe process was patched.");
    return injected;
}

bool WaitAndInject(int timeoutSeconds, bool quiet) {
    const DWORD deadline = GetTickCount() + static_cast<DWORD>(timeoutSeconds) * 1000;
    while (GetTickCount() < deadline) {
        for (DWORD pid : FindExplorerProcesses()) {
            if (IsModuleLoaded(pid, kCoreDllName))
                return true;
        }
        if (InjectIntoRunningExplorers(quiet) > 0)
            return true;
        Sleep(100);
    }
    return false;
}
