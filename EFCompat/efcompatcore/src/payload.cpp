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

#include <bcrypt.h>
#include <strsafe.h>
#include <wininet.h>

#include <atomic>
#include <mutex>

namespace efc {

namespace {

#if defined(_M_ARM64) || defined(_M_ARM64EC)
constexpr const wchar_t* kDownloadUrl =
    L"https://msdl.microsoft.com/download/symbols/explorerframe.dll/1187AEC054e000/explorerframe.dll";
constexpr const wchar_t* kExpectedSha256 =
    L"7f76b0e033e7c9ae01acdade97f8f857bb205dabb1f1aff59dbb489792454ea8";
#else
constexpr const wchar_t* kDownloadUrl =
    L"https://msdl.microsoft.com/download/symbols/explorerframe.dll/3691089927d000/explorerframe.dll";
constexpr const wchar_t* kExpectedSha256 =
    L"22689659425c7cb765a2d908e84a075482d4ca8abc0e9261c2d6b07bf71d89ad";
#endif

std::mutex g_payloadLock;
HANDLE g_pinnedFile = INVALID_HANDLE_VALUE;
std::atomic<bool> g_cancelRequested{false};

SRWLOCK g_inetLock = SRWLOCK_INIT;
HINTERNET g_inetHandle = nullptr;
HINTERNET g_urlHandle = nullptr;

constexpr const wchar_t* kHexDigits = L"0123456789abcdef";

void PublishCancelHandle(HINTERNET* slot, HINTERNET handle) {
    AcquireSRWLockExclusive(&g_inetLock);
    *slot = handle;
    ReleaseSRWLockExclusive(&g_inetLock);
}

bool ClaimCancelHandle(HINTERNET* slot, HINTERNET handle) {
    bool taken = false;
    AcquireSRWLockExclusive(&g_inetLock);
    if (*slot == handle) {
        *slot = nullptr;
        taken = true;
    }
    ReleaseSRWLockExclusive(&g_inetLock);
    return taken;
}

bool IsCancelled() {
    return g_cancelRequested.load(std::memory_order_relaxed);
}

bool ComputeSha256Handle(HANDLE file, std::wstring& outHex) {
    outHex.clear();
    if (file == nullptr || file == INVALID_HANDLE_VALUE)
        return false;

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    PBYTE object = nullptr;
    DWORD objectSize = 0;
    DWORD resultSize = 0;
    BYTE digest[32];
    BYTE buffer[8192];

    auto closeAll = [&]() {
        if (hash)
            BCryptDestroyHash(hash);
        if (object)
            HeapFree(GetProcessHeap(), 0, object);
        if (algorithm)
            BCryptCloseAlgorithmProvider(algorithm, 0);
    };

    LARGE_INTEGER zero{};
    SetFilePointerEx(file, zero, nullptr, FILE_BEGIN);

    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        return false;
    if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize),
                          sizeof(objectSize), &resultSize, 0) < 0 ||
        objectSize == 0) {
        closeAll();
        return false;
    }
    object = static_cast<PBYTE>(HeapAlloc(GetProcessHeap(), 0, objectSize));
    if (!object) {
        closeAll();
        return false;
    }
    if (BCryptCreateHash(algorithm, &hash, object, objectSize, nullptr, 0, 0) < 0) {
        closeAll();
        return false;
    }

    bool ok = true;
    for (;;) {
        DWORD read = 0;
        if (!ReadFile(file, buffer, sizeof(buffer), &read, nullptr) || IsCancelled()) {
            ok = false;
            break;
        }
        if (read == 0)
            break;
        if (BCryptHashData(hash, buffer, read, 0) < 0) {
            ok = false;
            break;
        }
    }

    if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0) {
        outHex.resize(64);
        for (int i = 0; i < 32; ++i) {
            outHex[i * 2] = kHexDigits[(digest[i] >> 4) & 0xF];
            outHex[i * 2 + 1] = kHexDigits[digest[i] & 0xF];
        }
    } else {
        ok = false;
        outHex.clear();
    }

    closeAll();
    return ok;
}

bool HashMatchesExpected(const std::wstring& expected, const std::wstring& actual) {
    if (expected.empty() || actual.empty())
        return false;
    return _wcsicmp(expected.c_str(), actual.c_str()) == 0;
}

bool CopyFileAtomic(const std::wstring& source, const std::wstring& destination) {
    if (!FileExists(source))
        return false;

    std::wstring temporary = destination + L".tmp";
    DeleteFileW(temporary.c_str());
    if (!CopyFileW(source.c_str(), temporary.c_str(), FALSE))
        return false;

    if (!MoveFileExW(temporary.c_str(), destination.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        return false;
    }
    return true;
}

bool CopyResourceFile(const std::wstring& sourceDir, const std::wstring& destinationDir,
                      const std::wstring& subDir, const wchar_t* fileName) {
    std::wstring source = JoinPath(JoinPath(sourceDir, subDir), fileName);
    std::wstring destination = JoinPath(JoinPath(destinationDir, subDir), fileName);

    if (FileExists(destination))
        return true;
    if (!FileExists(source))
        return false;
    if (!EnsureDirectoryTree(JoinPath(destinationDir, subDir)))
        return false;
    return CopyFileAtomic(source, destination);
}

bool PrepareResources(std::wstring* errorMessage) {
    std::wstring windowsDir;
    std::wstring systemDir;
    wchar_t buffer[MAX_PATH];

    DWORD length = GetSystemWindowsDirectoryW(buffer, ARRAYSIZE(buffer));
    if (length == 0 || length >= ARRAYSIZE(buffer)) {
        if (errorMessage)
            *errorMessage = L"GetSystemWindowsDirectoryW failed";
        return false;
    }
    windowsDir.assign(buffer, length);

    length = GetSystemDirectoryW(buffer, ARRAYSIZE(buffer));
    if (length == 0 || length >= ARRAYSIZE(buffer)) {
        if (errorMessage)
            *errorMessage = L"GetSystemDirectoryW failed";
        return false;
    }
    systemDir.assign(buffer, length);

    // <payload>\SystemResources\explorerframe.dll.mun sits one level above the
    // architecture folder, which is where the classic DLL looks for it.
    std::wstring payloadRoot = PayloadRootDir();
    if (!CopyResourceFile(windowsDir, payloadRoot, L"SystemResources",
                          L"explorerframe.dll.mun")) {
        LogWrite(kLogError, L"Failed to copy explorerframe.dll.mun: %lu", GetLastError());
        if (errorMessage)
            *errorMessage = L"explorerframe.dll.mun is missing from SystemResources";
        return false;
    }

    // MUI files live in System32\<lang>\explorerframe.dll.mui.
    wchar_t languages[512];
    ULONG languageCount = 0;
    ULONG languagesLength = ARRAYSIZE(languages);
    if (!GetThreadPreferredUILanguages(
            MUI_LANGUAGE_NAME | MUI_MERGE_SYSTEM_FALLBACK | MUI_MERGE_USER_FALLBACK,
            &languageCount, languages, &languagesLength)) {
        LogWrite(kLogError, L"GetThreadPreferredUILanguages failed: %lu", GetLastError());
        if (errorMessage)
            *errorMessage = L"GetThreadPreferredUILanguages failed";
        return false;
    }

    bool anyCopied = false;
    std::wstring payloadDir = PayloadDir();
    for (const wchar_t* language = languages; *language;
         language += wcslen(language) + 1) {
        if (CopyResourceFile(systemDir, payloadDir, language, L"explorerframe.dll.mui"))
            anyCopied = true;
    }

    // Setup usually runs as SYSTEM, whose UI language is not the language the
    // logged-on user's Explorer will ask for. Every installed language is
    // pre-copied so the classic DLL always finds its MUI, whichever user logs on.
    std::wstring pattern = JoinPath(systemDir, L"*");
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                std::wstring languageDir = JoinPath(systemDir, data.cFileName);
                std::wstring mui = JoinPath(languageDir, L"explorerframe.dll.mui");
                if (FileExists(mui)) {
                    if (CopyResourceFile(systemDir, payloadDir, data.cFileName,
                                         L"explorerframe.dll.mui"))
                        anyCopied = true;
                }
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }

    if (!anyCopied) {
        LogWrite(kLogError, L"No explorerframe.dll.mui found in %s", systemDir.c_str());
        if (errorMessage)
            *errorMessage = L"No explorerframe.dll.mui found";
    }
    return anyCopied;
}

// Copy the classic DLL that the published Windhawk mod already downloaded, so
// that migrating from the mod needs no new download. The caller hash-checks it.
std::wstring PublishedWindhawkModPath() {
    std::wstring path = L"C:\\ProgramData\\Windhawk\\Engine\\ModsWritable\\mod-storage\\"
                        L"classic-explorerframe\\";
    path += ArchSubdir();
    path += L"\\explorerframe.dll";
    return path;
}

bool DownloadClassicDll(const Config& config, std::wstring* errorMessage) {
    EnsureDirectoryTree(PayloadDir());

    HINTERNET internet = InternetOpenW(L"QTTabBar-EFCompat/1.0",
                                       INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!internet) {
        if (errorMessage)
            *errorMessage = L"InternetOpenW failed";
        return false;
    }
    PublishCancelHandle(&g_inetHandle, internet);

    if (IsCancelled()) {
        if (ClaimCancelHandle(&g_inetHandle, internet))
            InternetCloseHandle(internet);
        if (errorMessage)
            *errorMessage = L"cancelled";
        return false;
    }

    HINTERNET url = InternetOpenUrlW(
        internet, config.downloadUrl.c_str(), nullptr, 0,
        INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
    if (!url) {
        LogWrite(kLogError, L"InternetOpenUrlW failed: %lu", GetLastError());
        if (ClaimCancelHandle(&g_inetHandle, internet))
            InternetCloseHandle(internet);
        if (errorMessage)
            *errorMessage = L"InternetOpenUrlW failed";
        return false;
    }
    PublishCancelHandle(&g_urlHandle, url);

    std::wstring temporary = ClassicDllTempPath();
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (ClaimCancelHandle(&g_urlHandle, url))
            InternetCloseHandle(url);
        if (ClaimCancelHandle(&g_inetHandle, internet))
            InternetCloseHandle(internet);
        if (errorMessage)
            *errorMessage = L"cannot create the temporary file";
        return false;
    }

    BYTE buffer[8192];
    DWORD read = 0;
    DWORD written = 0;
    unsigned long long total = 0;
    bool ok = true;

    for (;;) {
        if (IsCancelled()) {
            ok = false;
            break;
        }
        if (!InternetReadFile(url, buffer, sizeof(buffer), &read)) {
            ok = false;
            break;
        }
        if (read == 0)
            break;
        if (!WriteFile(file, buffer, read, &written, nullptr) || written != read) {
            ok = false;
            break;
        }
        total += read;
    }
    CloseHandle(file);

    if (ClaimCancelHandle(&g_urlHandle, url))
        InternetCloseHandle(url);
    url = nullptr;
    if (ClaimCancelHandle(&g_inetHandle, internet))
        InternetCloseHandle(internet);
    internet = nullptr;

    if (!ok || total == 0) {
        DeleteFileW(temporary.c_str());
        if (errorMessage)
            *errorMessage = L"download failed";
        return false;
    }

    std::wstring actual;
    {
        HANDLE downloaded = CreateFileW(temporary.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (downloaded == INVALID_HANDLE_VALUE) {
            DeleteFileW(temporary.c_str());
            if (errorMessage)
                *errorMessage = L"cannot reopen the downloaded file";
            return false;
        }
        bool hashed = ComputeSha256Handle(downloaded, actual);
        CloseHandle(downloaded);
        if (!hashed) {
            DeleteFileW(temporary.c_str());
            if (errorMessage)
                *errorMessage = L"cannot hash the downloaded file";
            return false;
        }
    }

    if (!HashMatchesExpected(config.expectedSha256, actual)) {
        LogWrite(kLogError, L"Downloaded explorerframe.dll hash mismatch: %s", actual.c_str());
        DeleteFileW(temporary.c_str());
        if (errorMessage)
            *errorMessage = L"downloaded file hash mismatch";
        return false;
    }

    if (IsCancelled() || !MoveFileExW(temporary.c_str(), ClassicDllPath().c_str(),
                                      MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        if (errorMessage)
            *errorMessage = L"cannot move the downloaded file into place";
        return false;
    }

    LogWrite(kLogInfo, L"Downloaded classic explorerframe.dll (%llu bytes)", total);
    return true;
}

} // namespace

const wchar_t* DefaultDownloadUrl() {
    return kDownloadUrl;
}

const wchar_t* DefaultSha256() {
    return kExpectedSha256;
}

void CancelPayloadWork() {
    g_cancelRequested.store(true, std::memory_order_relaxed);
    AcquireSRWLockExclusive(&g_inetLock);
    HINTERNET url = g_urlHandle;
    g_urlHandle = nullptr;
    HINTERNET internet = g_inetHandle;
    g_inetHandle = nullptr;
    ReleaseSRWLockExclusive(&g_inetLock);
    if (url)
        InternetCloseHandle(url);
    if (internet)
        InternetCloseHandle(internet);
}

bool ComputeFileSha256(const std::wstring& path, std::wstring& hex) {
    hex.clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    bool ok = ComputeSha256Handle(file, hex);
    CloseHandle(file);
    return ok;
}

bool ClassicDllPinned() {
    std::lock_guard<std::mutex> guard(g_payloadLock);
    return g_pinnedFile != INVALID_HANDLE_VALUE;
}

bool PinClassicDll(const Config& config, std::wstring* errorMessage) {
    std::lock_guard<std::mutex> guard(g_payloadLock);
    if (g_pinnedFile != INVALID_HANDLE_VALUE)
        return true;

    std::wstring path = ClassicDllPath();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (errorMessage)
            *errorMessage = L"classic explorerframe.dll is missing";
        return false;
    }

    std::wstring actual;
    bool hashed = ComputeSha256Handle(file, actual);
    if (!hashed || !HashMatchesExpected(config.expectedSha256, actual)) {
        CloseHandle(file);
        LogWrite(kLogError, L"Refusing %s (hash: %s)", path.c_str(),
                 hashed ? actual.c_str() : L"<unreadable>");
        if (errorMessage)
            *errorMessage = L"classic explorerframe.dll failed the hash check";
        return false;
    }

    g_pinnedFile = file;
    LogWrite(kLogInfo, L"Pinned classic copy: %s", path.c_str());
    return true;
}

void UnpinClassicDll() {
    std::lock_guard<std::mutex> guard(g_payloadLock);
    if (g_pinnedFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_pinnedFile);
        g_pinnedFile = INVALID_HANDLE_VALUE;
    }
}

bool EnsurePayload(const Config& config, bool allowDownload, const std::wstring& source,
                   std::wstring* errorMessage) {
    if (!IsSupportedBuild()) {
        if (errorMessage)
            *errorMessage = L"Windows 11 24H2 (build 26100) or later is required";
        return false;
    }

    g_cancelRequested.store(false, std::memory_order_relaxed);

    if (!EnsureDirectoryTree(PayloadDir())) {
        if (errorMessage)
            *errorMessage = L"cannot create the payload folder";
        return false;
    }

    // Already deployed and valid.
    if (FileExists(ClassicDllPath())) {
        if (PinClassicDll(config, nullptr)) {
            return PrepareResources(errorMessage);
        }
        // Stale or wrong build: drop it so the next step can replace it.
        UnpinClassicDll();
    }

    auto adopt = [&](const std::wstring& candidate) -> bool {
        if (!FileExists(candidate))
            return false;

        std::wstring actual;
        HANDLE file = CreateFileW(candidate.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        bool hashed = ComputeSha256Handle(file, actual);
        CloseHandle(file);
        if (!hashed || !HashMatchesExpected(config.expectedSha256, actual))
            return false;

        if (_wcsicmp(candidate.c_str(), ClassicDllPath().c_str()) != 0 &&
            !CopyFileAtomic(candidate, ClassicDllPath()))
            return false;

        return PinClassicDll(config, errorMessage);
    };

    // 1. Payload shipped next to the installer / provided by the caller.
    if (!source.empty() && adopt(source)) {
        return PrepareResources(errorMessage);
    }

    // 2. Payload already downloaded by the published Windhawk mod.
    if (adopt(PublishedWindhawkModPath())) {
        return PrepareResources(errorMessage);
    }

    // 3. Download from the Microsoft symbol server.
    if (!allowDownload) {
        if (errorMessage)
            *errorMessage = L"classic explorerframe.dll is not deployed and downloading is disabled";
        return false;
    }

    LogWrite(kLogInfo, L"Downloading %s", config.downloadUrl.c_str());
    if (!DownloadClassicDll(config, errorMessage))
        return false;
    if (!PinClassicDll(config, errorMessage))
        return false;

    return PrepareResources(errorMessage);
}

} // namespace efc
