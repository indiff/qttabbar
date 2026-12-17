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

#include "efc_common.h"
#include "efc_frame.h"

#include <MinHook.h>

#include <atomic>
#include <vector>

// kernel32 export, not declared by the public headers.
extern "C" NTSYSAPI USHORT NTAPI RtlCaptureStackBackTrace(ULONG framesToSkip,
                                                          ULONG framesToCapture,
                                                          PVOID* backTrace,
                                                          PULONG backTraceHash);

namespace efc {

namespace {

bool g_hooksInstalled = false;
thread_local bool t_inFileHook = false;
thread_local bool t_inLibHook = false;

// This MinHook build has no MH_ALL_HOOKS: keep the targets we hooked so
// enabling and disabling is per function.
std::vector<void*> g_hookedTargets;

std::vector<std::wstring> g_frameConsumers;
std::wstring g_classicPath;

// Very small cache: module handle -> "is a frame consumer".
struct ConsumerCacheEntry {
    HMODULE module;
    bool matched;
};
// The cache is per thread: the detours run on arbitrary threads and a shared,
// unsynchronised cache would be a data race.
thread_local ConsumerCacheEntry g_consumerCache[16]{};
thread_local size_t g_consumerCacheCursor = 0;

std::atomic<unsigned long long> g_skippedLogCount{0};

bool IsExplorerFrameByName(const wchar_t* name) {
    if (!name)
        return false;
    const wchar_t* base = wcsrchr(name, L'\\');
    base = base ? base + 1 : name;
    return _wcsicmp(base, L"explorerframe.dll") == 0;
}

bool IsConsumerModulePath(const std::wstring& path) {
    std::wstring base = BaseNameOf(path);
    for (const std::wstring& consumer : g_frameConsumers) {
        if (_wcsicmp(base.c_str(), consumer.c_str()) == 0)
            return true;
    }
    return false;
}

bool CachedConsumerLookup(HMODULE module, bool* found, bool* matched) {
    for (size_t i = 0; i < ARRAYSIZE(g_consumerCache); ++i) {
        if (g_consumerCache[i].module == module) {
            *found = true;
            *matched = g_consumerCache[i].matched;
            return true;
        }
    }
    return false;
}

void CacheConsumerLookup(HMODULE module, bool matched) {
    g_consumerCache[g_consumerCacheCursor].module = module;
    g_consumerCache[g_consumerCacheCursor].matched = matched;
    g_consumerCacheCursor = (g_consumerCacheCursor + 1) % ARRAYSIZE(g_consumerCache);
}

bool IsCallStackFromConsumer() {
    void* frames[32];
    USHORT count = RtlCaptureStackBackTrace(1, ARRAYSIZE(frames), frames, nullptr);
    for (USHORT i = 0; i < count; ++i) {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCWSTR>(frames[i]), &module) ||
            !module) {
            continue;
        }

        bool found = false;
        bool matched = false;
        if (CachedConsumerLookup(module, &found, &matched)) {
            if (matched)
                return true;
            continue;
        }

        wchar_t modulePath[MAX_PATH];
        if (!GetModuleFileNameW(module, modulePath, ARRAYSIZE(modulePath)))
            continue;

        bool isConsumer = IsConsumerModulePath(modulePath);
        CacheConsumerLookup(module, isConsumer);
        if (isConsumer) {
            LogWrite(kLogDebug, L"Frame consumer in call stack: %s", modulePath);
            return true;
        }
    }
    return false;
}

bool PointsIntoSystemDir(const std::wstring& fullPath) {
    wchar_t systemDir[MAX_PATH];
    DWORD length = GetSystemDirectoryW(systemDir, ARRAYSIZE(systemDir));
    if (length == 0 || length >= ARRAYSIZE(systemDir))
        return false;
    if (fullPath.size() <= length)
        return false;
    if (_wcsnicmp(fullPath.c_str(), systemDir, length) != 0)
        return false;
    return fullPath[length] == L'\\';
}

bool ShouldRedirectFileRead(const wchar_t* fileName, DWORD desiredAccess) {
    if (!fileName || t_inFileHook)
        return false;
    if (g_classicPath.empty() || !ClassicDllPinned())
        return false;
    if (!IsExplorerFrameByName(fileName))
        return false;

    // Only plain reads are redirected; anything that wants to modify the file
    // keeps talking to the real System32 copy.
    if (desiredAccess & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA |
                         FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA | DELETE)) {
        return false;
    }

    // Resolve relative to the current directory: a bare "explorerframe.dll"
    // becomes C:\Windows\System32\explorerframe.dll in this process.
    wchar_t fullPath[MAX_PATH];
    DWORD chars = GetFullPathNameW(fileName, ARRAYSIZE(fullPath), fullPath, nullptr);
    if (chars == 0 || chars >= ARRAYSIZE(fullPath))
        return false;

    if (_wcsicmp(fullPath, g_classicPath.c_str()) == 0)
        return false;
    if (!PointsIntoSystemDir(fullPath))
        return false;

    if (!IsCallStackFromConsumer()) {
        const unsigned long long count =
            g_skippedLogCount.fetch_add(1, std::memory_order_relaxed) + 1;
        if (count <= 20 || (count % 500) == 0) {
            LogWrite(kLogDebug, L"Skipped explorerframe.dll read (caller not a frame consumer): %s",
                     fullPath);
        }
        return false;
    }
    return true;
}

bool ShouldRedirectLibraryLoad(const wchar_t* fileName) {
    if (!fileName || t_inLibHook)
        return false;
    if (g_classicPath.empty() || !ClassicDllPinned())
        return false;
    if (!IsExplorerFrameByName(fileName))
        return false;
    return _wcsicmp(fileName, g_classicPath.c_str()) != 0;
}

bool HasFolderWindow() {
    struct Context {
        DWORD pid;
        bool found;
    } context{GetCurrentProcessId(), false};

    EnumWindows(
        [](HWND window, LPARAM param) -> BOOL {
            Context* ctx = reinterpret_cast<Context*>(param);
            DWORD pid = 0;
            wchar_t className[64];
            if (GetWindowThreadProcessId(window, &pid) && pid == ctx->pid &&
                GetClassNameW(window, className, ARRAYSIZE(className)) &&
                _wcsicmp(className, L"CabinetWClass") == 0) {
                ctx->found = true;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&context));

    return context.found;
}

// ---------------------------------------------------------------------------
// Detours
// ---------------------------------------------------------------------------
using CreateFileW_t = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES,
                                      DWORD, DWORD, HANDLE);
using CreateFileA_t = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES,
                                      DWORD, DWORD, HANDLE);
using CreateFile2_t = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, DWORD, void*);
using LoadLibraryExW_t = HMODULE(WINAPI*)(LPCWSTR, HANDLE, DWORD);

CreateFileW_t s_createFileW = nullptr;
CreateFileA_t s_createFileA = nullptr;
CreateFile2_t s_createFile2 = nullptr;
LoadLibraryExW_t s_loadLibraryExW = nullptr;

HANDLE OpenClassicCopy(DWORD desiredAccess, DWORD shareMode,
                       LPSECURITY_ATTRIBUTES security, DWORD disposition,
                       DWORD flagsAndAttributes, HANDLE templateFile,
                       const wchar_t* originalName) {
    t_inFileHook = true;
    HANDLE handle = s_createFileW(g_classicPath.c_str(), desiredAccess, shareMode, security,
                                  disposition, flagsAndAttributes, templateFile);
    DWORD error = GetLastError();
    t_inFileHook = false;

    if (handle != INVALID_HANDLE_VALUE) {
        LogWrite(kLogDebug, L"Redirected %s -> %s", originalName, g_classicPath.c_str());
        SetLastError(0);
        return handle;
    }
    SetLastError(error);
    return INVALID_HANDLE_VALUE;
}

HANDLE WINAPI CreateFileW_Detour(LPCWSTR fileName, DWORD desiredAccess, DWORD shareMode,
                                 LPSECURITY_ATTRIBUTES security, DWORD disposition,
                                 DWORD flagsAndAttributes, HANDLE templateFile) {
    if (ShouldRedirectFileRead(fileName, desiredAccess)) {
        HANDLE redirected = OpenClassicCopy(desiredAccess, shareMode, security, disposition,
                                            flagsAndAttributes, templateFile, fileName);
        if (redirected != INVALID_HANDLE_VALUE)
            return redirected;
    }
    return s_createFileW(fileName, desiredAccess, shareMode, security, disposition,
                         flagsAndAttributes, templateFile);
}

HANDLE WINAPI CreateFileA_Detour(LPCSTR fileName, DWORD desiredAccess, DWORD shareMode,
                                 LPSECURITY_ATTRIBUTES security, DWORD disposition,
                                 DWORD flagsAndAttributes, HANDLE templateFile) {
    wchar_t wideName[MAX_PATH];
    wchar_t fullPath[MAX_PATH];
    bool redirected = false;

    if (fileName && s_createFileW) {
        if (MultiByteToWideChar(CP_ACP, 0, fileName, -1, wideName, ARRAYSIZE(wideName)) > 0) {
            DWORD chars = GetFullPathNameW(wideName, ARRAYSIZE(fullPath), fullPath, nullptr);
            if (chars > 0 && chars < ARRAYSIZE(fullPath))
                redirected = ShouldRedirectFileRead(fullPath, desiredAccess);
        }
    }

    if (redirected) {
        HANDLE handle = OpenClassicCopy(desiredAccess, shareMode, security, disposition,
                                        flagsAndAttributes, templateFile, wideName);
        if (handle != INVALID_HANDLE_VALUE)
            return handle;
    }
    return s_createFileA(fileName, desiredAccess, shareMode, security, disposition,
                         flagsAndAttributes, templateFile);
}

HANDLE WINAPI CreateFile2_Detour(LPCWSTR fileName, DWORD desiredAccess, DWORD shareMode,
                                 DWORD disposition, void* parameters) {
    if (ShouldRedirectFileRead(fileName, desiredAccess)) {
        HANDLE handle = OpenClassicCopy(desiredAccess, shareMode, nullptr, disposition,
                                        FILE_ATTRIBUTE_NORMAL, nullptr, fileName);
        if (handle != INVALID_HANDLE_VALUE)
            return handle;
    }
    return s_createFile2(fileName, desiredAccess, shareMode, disposition, parameters);
}

HMODULE WINAPI LoadLibraryExW_Detour(LPCWSTR fileName, HANDLE file, DWORD flags) {
    if (!fileName || file != nullptr)
        return s_loadLibraryExW(fileName, file, flags);
    if (!ShouldRedirectLibraryLoad(fileName))
        return s_loadLibraryExW(fileName, file, flags);
    if (t_inLibHook)
        return s_loadLibraryExW(fileName, file, flags);

    t_inLibHook = true;

    constexpr DWORD kResourceOnlyFlags = LOAD_LIBRARY_AS_DATAFILE |
                                         LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE |
                                         LOAD_LIBRARY_AS_IMAGE_RESOURCE;
    constexpr DWORD kSearchFlags = LOAD_WITH_ALTERED_SEARCH_PATH |
                                   LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                                   LOAD_LIBRARY_SEARCH_APPLICATION_DIR |
                                   LOAD_LIBRARY_SEARCH_USER_DIRS |
                                   LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;

    DWORD redirectFlags = flags;
    if (!(flags & kResourceOnlyFlags)) {
        // Image loads must resolve imports from System32 only, never from the
        // payload folder (which contains no system DLLs).
        redirectFlags = (flags & ~kSearchFlags) | LOAD_LIBRARY_SEARCH_SYSTEM32;
    }

    HMODULE module = s_loadLibraryExW(g_classicPath.c_str(), file, redirectFlags);
    DWORD error = GetLastError();
    t_inLibHook = false;

    if (module) {
        LogWrite(kLogInfo, L"Redirected LoadLibraryExW(%s) -> %s", fileName, g_classicPath.c_str());
        SetLastError(0);
        return module;
    }

    LogWrite(kLogError, L"Redirecting %s failed (%lu), falling back to the system DLL",
             fileName, error);
    SetLastError(error);
    return s_loadLibraryExW(fileName, file, flags);
}

} // namespace

bool IsSystemExplorerFrameInUse() {
    std::wstring classicPath = ClassicDllPath();
    if (GetModuleHandleW(classicPath.c_str()))
        return false; // A previously loaded classic copy is in charge already.
    if (!GetModuleHandleW(L"explorerframe.dll"))
        return false; // Nothing loaded yet: our hooks can still win the race.

    if (HasFolderWindow())
        return true;

    LogWrite(kLogInfo,
             L"System32\\explorerframe.dll is loaded but no folder window uses it yet");
    return false;
}

bool InstallFrameRedirect(const Config& config) {
    if (g_hooksInstalled)
        return true;

    g_frameConsumers = config.frameConsumers;
    g_classicPath = ClassicDllPath();
    if (g_classicPath.empty()) {
        SetLastMessage(L"payload path is empty");
        return false;
    }
    if (!ClassicDllPinned()) {
        SetLastMessage(L"classic explorerframe.dll is not pinned");
        return false;
    }

    g_skippedLogCount.store(0, std::memory_order_relaxed);

    MH_STATUS status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        LogWrite(kLogError, L"MH_Initialize failed: %d", static_cast<int>(status));
        SetLastMessage(L"MH_Initialize failed (%d)", static_cast<int>(status));
        return false;
    }

    HMODULE kernelBase = GetModuleHandleW(L"kernelbase.dll");
    if (!kernelBase) {
        SetLastMessage(L"kernelbase.dll is not loaded");
        return false;
    }

    g_hookedTargets.clear();

    auto addHook = [&](void* target, void* detour, void** original,
                       const wchar_t* name) -> bool {
        if (!target)
            return false;
        MH_STATUS createStatus = MH_CreateHook(target, detour, original);
        if (createStatus != MH_OK) {
            LogWrite(kLogError, L"MH_CreateHook(%s) failed: %d", name,
                     static_cast<int>(createStatus));
            return false;
        }
        g_hookedTargets.push_back(target);
        LogWrite(kLogInfo, L"Hooked %s", name);
        return true;
    };

    addHook(reinterpret_cast<void*>(GetProcAddress(kernelBase, "LoadLibraryExW")),
            reinterpret_cast<void*>(&LoadLibraryExW_Detour),
            reinterpret_cast<void**>(&s_loadLibraryExW), L"kernelbase!LoadLibraryExW");
    addHook(reinterpret_cast<void*>(GetProcAddress(kernelBase, "CreateFileW")),
            reinterpret_cast<void*>(&CreateFileW_Detour),
            reinterpret_cast<void**>(&s_createFileW), L"kernelbase!CreateFileW");
    addHook(reinterpret_cast<void*>(GetProcAddress(kernelBase, "CreateFileA")),
            reinterpret_cast<void*>(&CreateFileA_Detour),
            reinterpret_cast<void**>(&s_createFileA), L"kernelbase!CreateFileA");
    addHook(reinterpret_cast<void*>(GetProcAddress(kernelBase, "CreateFile2")),
            reinterpret_cast<void*>(&CreateFile2_Detour),
            reinterpret_cast<void**>(&s_createFile2), L"kernelbase!CreateFile2");

    if (g_hookedTargets.empty()) {
        MH_Uninitialize();
        SetLastMessage(L"no API could be hooked");
        return false;
    }

    bool anyEnabled = false;
    for (void* target : g_hookedTargets) {
        status = MH_EnableHook(target);
        if (status == MH_OK) {
            anyEnabled = true;
        } else {
            LogWrite(kLogError, L"MH_EnableHook(%p) failed: %d", target,
                     static_cast<int>(status));
        }
    }

    if (!anyEnabled) {
        MH_Uninitialize();
        SetLastMessage(L"MH_EnableHook failed for every target");
        return false;
    }

    g_hooksInstalled = true;
    LogWrite(kLogInfo, L"Frame redirect active (consumers: %s)",
             JoinList(g_frameConsumers).c_str());
    return true;
}

void UninstallFrameRedirect() {
    if (!g_hooksInstalled)
        return;
    for (void* target : g_hookedTargets)
        MH_DisableHook(target);
    g_hookedTargets.clear();
    MH_Uninitialize();
    g_hooksInstalled = false;
    LogWrite(kLogInfo, L"Frame redirect removed");
}

} // namespace efc
