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

#include <shlobj.h>
#include <strsafe.h>
#include <winternl.h>

#include <atomic>
#include <mutex>

namespace efc {

namespace {

std::mutex g_rootLock;
std::wstring g_rootDir;

constexpr size_t kMaxPathBuffer = 4096;

} // namespace

// ---------------------------------------------------------------------------
// Architecture / OS version
// ---------------------------------------------------------------------------
const wchar_t* ArchSubdir() {
#if defined(_M_ARM64) || defined(_M_ARM64EC)
    return L"ARM64";
#else
    return L"x64";
#endif
}

bool QueryBuildNumber(DWORD* build) {
    if (!build)
        return false;

    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    static RtlGetVersionFn rtlGetVersion = []() -> RtlGetVersionFn {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll)
            return nullptr;
        return reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
    }();

    if (!rtlGetVersion)
        return false;

    RTL_OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    if (rtlGetVersion(&info) != 0)
        return false;

    *build = info.dwBuildNumber;
    return true;
}

bool IsSupportedBuild(DWORD* build) {
    DWORD current = 0;
    if (!QueryBuildNumber(&current))
        return false;
    if (build)
        *build = current;
    return current >= kMinimumBuild;
}

bool IsExplorerHost() {
    std::wstring image = ModulePath(nullptr);
    if (image.empty())
        return false;
    return _wcsicmp(BaseNameOf(image).c_str(), L"explorer.exe") == 0;
}

// ---------------------------------------------------------------------------
// Module / path helpers
// ---------------------------------------------------------------------------
std::wstring ModulePath(HMODULE module) {
    wchar_t stackBuffer[MAX_PATH];
    DWORD copied = GetModuleFileNameW(module, stackBuffer, ARRAYSIZE(stackBuffer));
    if (copied == 0)
        return std::wstring();

    if (copied < ARRAYSIZE(stackBuffer))
        return std::wstring(stackBuffer, copied);

    // Truncated: retry with a larger buffer, doubling until it fits.
    std::vector<wchar_t> heapBuffer(1024);
    for (;;) {
        heapBuffer.resize(heapBuffer.size() * 2);
        copied = GetModuleFileNameW(module, heapBuffer.data(),
                                    static_cast<DWORD>(heapBuffer.size()));
        if (copied == 0)
            return std::wstring();
        if (copied < heapBuffer.size())
            return std::wstring(heapBuffer.data(), copied);
        if (heapBuffer.size() >= kMaxPathBuffer)
            return std::wstring();
    }
}

std::wstring ModuleDir(HMODULE module) {
    std::wstring path = ModulePath(module);
    if (path.empty())
        return std::wstring();
    const wchar_t* slash = wcsrchr(path.c_str(), L'\\');
    if (!slash)
        return std::wstring();
    return path.substr(0, static_cast<size_t>(slash - path.c_str()));
}

std::wstring BaseNameOf(const std::wstring& path) {
    const wchar_t* slash = wcsrchr(path.c_str(), L'\\');
    return slash ? std::wstring(slash + 1) : path;
}

std::wstring JoinPath(const std::wstring& base, const wchar_t* leaf) {
    if (base.empty())
        return leaf ? std::wstring(leaf) : std::wstring();
    if (!leaf || !*leaf)
        return base;
    std::wstring result = base;
    if (result.back() != L'\\')
        result.push_back(L'\\');
    result.append(leaf);
    return result;
}

std::wstring JoinPath(const std::wstring& base, const std::wstring& leaf) {
    return JoinPath(base, leaf.c_str());
}

bool EndsWithNoCase(const std::wstring& text, const wchar_t* suffix) {
    if (!suffix)
        return false;
    const size_t suffixLength = wcslen(suffix);
    if (text.size() < suffixLength)
        return false;
    return _wcsicmp(text.c_str() + (text.size() - suffixLength), suffix) == 0;
}

bool FileExists(const std::wstring& path) {
    if (path.empty())
        return false;
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool DirectoryExists(const std::wstring& path) {
    if (path.empty())
        return false;
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool EnsureDirectoryTree(const std::wstring& path) {
    if (path.empty())
        return false;
    if (DirectoryExists(path))
        return true;
    int result = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return result == ERROR_SUCCESS || result == ERROR_ALREADY_EXISTS ||
           result == ERROR_FILE_EXISTS;
}

bool DeleteFileQuiet(const std::wstring& path) {
    if (path.empty())
        return false;
    if (DeleteFileW(path.c_str()))
        return true;
    DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool RemoveDirectoryTree(const std::wstring& path) {
    if (path.empty() || !DirectoryExists(path))
        return true;

    std::wstring pattern = JoinPath(path, L"*");
    WIN32_FIND_DATAW data{};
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

// ---------------------------------------------------------------------------
// Root directory and derived paths
// ---------------------------------------------------------------------------
bool SetRootDir(const std::wstring& dir) {
    if (dir.empty())
        return false;
    std::wstring normalized = dir;
    while (!normalized.empty() &&
           (normalized.back() == L'\\' || normalized.back() == L'/')) {
        normalized.pop_back();
    }
    if (normalized.empty())
        return false;
    std::lock_guard<std::mutex> guard(g_rootLock);
    g_rootDir = normalized;
    return true;
}

bool SetRootFromModule(HMODULE module) {
    return SetRootDir(ModuleDir(module));
}

std::wstring RootDir() {
    std::lock_guard<std::mutex> guard(g_rootLock);
    return g_rootDir;
}

std::wstring PayloadRootDir() {
    return JoinPath(RootDir(), L"payload");
}

std::wstring PayloadDir() {
    return JoinPath(PayloadRootDir(), ArchSubdir());
}

std::wstring ClassicDllPath() {
    return JoinPath(PayloadDir(), L"explorerframe.dll");
}

std::wstring ClassicDllTempPath() {
    return ClassicDllPath() + L".tmp";
}

std::wstring ConfigPath() {
    return JoinPath(RootDir(), L"config.ini");
}

std::wstring LogDir() {
    return JoinPath(RootDir(), L"logs");
}

// ---------------------------------------------------------------------------
// Last message
// ---------------------------------------------------------------------------
namespace {

thread_local std::wstring g_lastMessage;

} // namespace

void SetLastMessage(const wchar_t* fmt, ...) {
    if (!fmt) {
        g_lastMessage.clear();
        return;
    }
    wchar_t buffer[1024];
    va_list args;
    va_start(args, fmt);
    StringCchVPrintfW(buffer, ARRAYSIZE(buffer), fmt, args);
    va_end(args);
    g_lastMessage.assign(buffer);
}

const std::wstring& LastMessage() {
    return g_lastMessage;
}

} // namespace efc
