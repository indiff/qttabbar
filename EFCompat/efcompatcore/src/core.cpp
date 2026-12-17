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
#include "efcompat_api.h"

#include <strsafe.h>

#include <atomic>
#include <mutex>

namespace efc {

namespace {

constexpr int kStateIdle = 0;
constexpr int kStateReady = 1;

std::atomic<int> g_state{kStateIdle};
HINSTANCE g_instance = nullptr;
std::mutex g_initLock;
Config g_config;

DWORD WINAPI InitializeThreadProc(LPVOID) {
    // Created from DllMain: give the loader a moment to release the loader lock
    // before MinHook suspends threads to patch the imports.
    Sleep(20);
    EfcInitialize(0);
    return 0;
}

} // namespace

} // namespace efc

using namespace efc;

extern "C" EFC_API int WINAPI EfcAbiVersion(void) {
    return kAbiVersion;
}

extern "C" EFC_API int WINAPI EfcEnsurePayload(int allowDownload, const wchar_t* sourcePath,
                                               const wchar_t* rootOverride) {
    if (rootOverride && *rootOverride) {
        if (!SetRootDir(rootOverride)) {
            SetLastMessage(L"invalid root folder: %s", rootOverride);
            return kErrArg;
        }
    } else if (!SetRootFromModule(g_instance)) {
        SetLastMessage(L"cannot determine the module folder");
        return kErrInternal;
    }

    Config config;
    LoadConfig(config);
    LogOpen(LogDir(), L"deploy", config.logLevel);

    LogWrite(kLogInfo, L"EnsurePayload: root=%s arch=%s allowDownload=%d",
             RootDir().c_str(), ArchSubdir(), allowDownload);

    std::wstring source = sourcePath ? std::wstring(sourcePath) : config.payloadSource;
    std::wstring error;
    if (!EnsurePayload(config, allowDownload != 0, source, &error)) {
        SetLastMessage(L"%s", error.empty() ? L"payload deployment failed" : error.c_str());
        LogWrite(kLogError, L"EnsurePayload failed: %s",
                 error.empty() ? L"unknown error" : error.c_str());
        return kErrPayload;
    }

    LogWrite(kLogInfo, L"EnsurePayload succeeded: %s", ClassicDllPath().c_str());
    return kOk;
}

extern "C" EFC_API int WINAPI EfcInitialize(int force) {
    if (g_state.load(std::memory_order_acquire) == kStateReady)
        return kOk;

    if (!force && !IsExplorerHost()) {
        SetLastMessage(L"efcompatcore.dll must run inside explorer.exe (image is not explorer.exe)");
        return kErrHost;
    }

    std::lock_guard<std::mutex> guard(g_initLock);
    if (g_state.load(std::memory_order_acquire) == kStateReady)
        return kOk;

    if (!SetRootFromModule(g_instance)) {
        SetLastMessage(L"cannot determine the module folder");
        return kErrInternal;
    }

    LoadConfig(g_config);

    LogOpen(LogDir(), IsExplorerHost() ? L"explorer" : L"core", g_config.logLevel);

    DWORD build = 0;
    if (!IsSupportedBuild(&build)) {
        SetLastMessage(L"Windows 11 build %lu is not supported (26100 or later required)", build);
        LogWrite(kLogError, L"Unsupported build %lu", build);
        return kErrUnsupportedBuild;
    }

    LogWrite(kLogInfo, L"Initialize: pid=%lu build=%lu arch=%s root=%s",
             GetCurrentProcessId(), build, ArchSubdir(), RootDir().c_str());

    std::wstring error;
    if (!EnsurePayload(g_config, g_config.allowDownload, g_config.payloadSource, &error)) {
        SetLastMessage(L"%s", error.empty() ? L"payload deployment failed" : error.c_str());
        LogWrite(kLogError, L"Payload not ready: %s",
                 error.empty() ? L"unknown error" : error.c_str());
        return kErrPayload;
    }

    if (IsSystemExplorerFrameInUse()) {
        SetLastMessage(L"folder windows already use System32\\explorerframe.dll; "
                       L"restart Explorer so the hooks are installed before the first window");
        LogWrite(kLogError, L"System explorerframe.dll already in use, hooks not installed");
        return kErrSystemDllInUse;
    }

    if (!InstallFrameRedirect(g_config)) {
        LogWrite(kLogError, L"InstallFrameRedirect failed: %s", LastMessage().c_str());
        return kErrHook;
    }

    g_state.store(kStateReady, std::memory_order_release);
    LogWrite(kLogInfo, L"Hooks installed in explorer.exe");
    return kOk;
}

extern "C" EFC_API int WINAPI EfcUninitialize(void) {
    std::lock_guard<std::mutex> guard(g_initLock);
    if (g_state.load(std::memory_order_acquire) == kStateReady)
        UninstallFrameRedirect();
    UnpinClassicDll();
    LogWrite(kLogInfo, L"Uninitialize: hooks removed");
    LogClose();
    g_state.store(kStateIdle, std::memory_order_release);
    return kOk;
}extern "C" EFC_API int WINAPI EfcPayloadReady(void) {
    return ClassicDllPinned() ? 1 : 0;
}

extern "C" EFC_API int WINAPI EfcVerifyPayload(wchar_t* hexOut, int cchHexOut) {
    Config config;
    LoadConfig(config);

    std::wstring actual;
    if (!ComputeFileSha256(ClassicDllPath(), actual)) {
        SetLastMessage(L"cannot hash %s", ClassicDllPath().c_str());
        return kErrPayload;
    }
    if (hexOut && cchHexOut > 0) {
        StringCchCopyNW(hexOut, static_cast<size_t>(cchHexOut), actual.c_str(),
                        static_cast<size_t>(cchHexOut) - 1);
    }
    if (_wcsicmp(actual.c_str(), config.expectedSha256.c_str()) != 0) {
        SetLastMessage(L"hash mismatch: %s", actual.c_str());
        return kErrPayload;
    }
    return kOk;
}

extern "C" EFC_API int WINAPI EfcGetLastMessage(wchar_t* buffer, int cchBuffer) {
    if (!buffer || cchBuffer <= 0)
        return 0;
    const std::wstring& message = LastMessage();
    StringCchCopyNW(buffer, static_cast<size_t>(cchBuffer), message.c_str(),
                    static_cast<size_t>(cchBuffer) - 1);
    return static_cast<int>(message.size());
}

extern "C" EFC_API int WINAPI EfcQueryStatus(wchar_t* buffer, int cchBuffer) {
    if (!buffer || cchBuffer <= 0)
        return 0;

    if (RootDir().empty())
        SetRootFromModule(g_instance);

    Config config;
    LoadConfig(config);

    DWORD build = 0;
    bool supported = IsSupportedBuild(&build);

    std::wstring payload = ClassicDllPath();
    bool exists = FileExists(payload);
    std::wstring actualHash;
    bool hashed = exists && ComputeFileSha256(payload, actualHash);
    bool hashOk = hashed && _wcsicmp(actualHash.c_str(), config.expectedSha256.c_str()) == 0;

    wchar_t text[1024];
    StringCchPrintfW(
        text, ARRAYSIZE(text),
        L"abi=%d\n"
        L"root=%s\n"
        L"payload=%s\n"
        L"payloadExists=%d\n"
        L"payloadHashOk=%d\n"
        L"payloadPinned=%d\n"
        L"build=%lu supported=%d\n"
        L"consumers=%s\n"
        L"logLevel=%d\n",
        kAbiVersion, RootDir().c_str(), payload.c_str(), exists ? 1 : 0, hashOk ? 1 : 0,
        ClassicDllPinned() ? 1 : 0, build, supported ? 1 : 0,
        JoinList(config.frameConsumers).c_str(), config.logLevel);

    const size_t length = wcslen(text);
    StringCchCopyNW(buffer, static_cast<size_t>(cchBuffer), text,
                    static_cast<size_t>(cchBuffer) - 1);
    return static_cast<int>(length);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    switch (reason) {
        case DLL_PROCESS_ATTACH: {
            g_instance = instance;
            DisableThreadLibraryCalls(instance);

            // Injected by efcompat.exe (or by the watchdog) into explorer.
            // Anything else only reacts to an explicit EfcInitialize call.
            if (IsExplorerHost()) {
                HANDLE thread = CreateThread(nullptr, 0, InitializeThreadProc, nullptr, 0, nullptr);
                if (thread)
                    CloseHandle(thread);
            }
            break;
        }
        case DLL_PROCESS_DETACH: {
            if (reserved == nullptr) {
                // FreeLibrary path. Removing hooks while explorer threads may
                // still be inside them is unsafe, so only release the pinned
                // payload and close the log. The hooks die with the mapping.
                UnpinClassicDll();
                LogClose();
            }
            break;
        }
        default:
            break;
    }
    return TRUE;
}
