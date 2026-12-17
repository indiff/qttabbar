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

#include <strsafe.h>

#include <atomic>

namespace efc {

namespace {

SRWLOCK g_logLock = SRWLOCK_INIT;
HANDLE g_logFile = INVALID_HANDLE_VALUE;
std::wstring g_logPath;
std::atomic<int> g_logLevel{kLogInfo};
std::atomic<unsigned long long> g_logBytes{0};

constexpr unsigned long long kMaxLogBytes = 4ull * 1024 * 1024;

void WriteLineUtf8(HANDLE file, const std::wstring& line) {
    if (line.empty())
        return;
    int needed = WideCharToMultiByte(CP_UTF8, 0, line.c_str(),
                                     static_cast<int>(line.size()), nullptr, 0,
                                     nullptr, nullptr);
    if (needed <= 0)
        return;
    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()),
                        utf8.data(), needed, nullptr, nullptr);
    DWORD written = 0;
    WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
}

void RotateIfNeededLocked(const std::wstring& dir) {
    if (g_logFile == INVALID_HANDLE_VALUE)
        return;
    if (g_logBytes.load(std::memory_order_relaxed) < kMaxLogBytes)
        return;

    CloseHandle(g_logFile);
    g_logFile = INVALID_HANDLE_VALUE;

    std::wstring rotated = g_logPath + L".1";
    DeleteFileW(rotated.c_str());
    MoveFileW(g_logPath.c_str(), rotated.c_str());

    g_logFile = CreateFileW(g_logPath.c_str(), FILE_APPEND_DATA,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    g_logBytes.store(0, std::memory_order_relaxed);
    (void)dir;
}

} // namespace

bool LogOpen(const std::wstring& dir, const wchar_t* tag, int level) {
    LogSetLevel(level);
    if (level == kLogOff)
        return true;

    EnsureDirectoryTree(dir);

    wchar_t fileName[128];
    StringCchPrintfW(fileName, ARRAYSIZE(fileName), L"efcompat-%s-%lu.log",
                     tag && *tag ? tag : L"core", GetCurrentProcessId());

    std::wstring path = JoinPath(dir, fileName);

    AcquireSRWLockExclusive(&g_logLock);
    if (g_logFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
    g_logPath = path;
    g_logFile = CreateFileW(path.c_str(), FILE_APPEND_DATA,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    g_logBytes.store(0, std::memory_order_relaxed);
    ReleaseSRWLockExclusive(&g_logLock);

    return g_logFile != INVALID_HANDLE_VALUE;
}

void LogClose() {
    AcquireSRWLockExclusive(&g_logLock);
    if (g_logFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
    ReleaseSRWLockExclusive(&g_logLock);
}

void LogSetLevel(int level) {
    if (level < kLogOff)
        level = kLogOff;
    if (level > kLogDebug)
        level = kLogDebug;
    g_logLevel.store(level, std::memory_order_relaxed);
}

int LogLevelValue() {
    return g_logLevel.load(std::memory_order_relaxed);
}

void LogWrite(LogLevel level, const wchar_t* fmt, ...) {
    if (!fmt || level > g_logLevel.load(std::memory_order_relaxed))
        return;

    wchar_t message[1024];
    va_list args;
    va_start(args, fmt);
    StringCchVPrintfW(message, ARRAYSIZE(message), fmt, args);
    va_end(args);

    SYSTEMTIME localTime{};
    GetLocalTime(&localTime);

    const wchar_t* tag = L"INFO";
    switch (level) {
        case kLogError:
            tag = L"ERROR";
            break;
        case kLogDebug:
            tag = L"DEBUG";
            break;
        default:
            break;
    }

    wchar_t line[1280];
    StringCchPrintfW(line, ARRAYSIZE(line),
                     L"%04u-%02u-%02u %02u:%02u:%02u.%03u [%lu:%lu] [%s] %s\r\n",
                     localTime.wYear, localTime.wMonth, localTime.wDay,
                     localTime.wHour, localTime.wMinute, localTime.wSecond,
                     localTime.wMilliseconds, GetCurrentProcessId(),
                     GetCurrentThreadId(), tag, message);

    OutputDebugStringW(line);

    AcquireSRWLockExclusive(&g_logLock);
    if (g_logFile != INVALID_HANDLE_VALUE) {
        RotateIfNeededLocked(LogDir());
        if (g_logFile != INVALID_HANDLE_VALUE) {
            WriteLineUtf8(g_logFile, line);
            g_logBytes.fetch_add(wcslen(line) * 3, std::memory_order_relaxed);
        }
    }
    ReleaseSRWLockExclusive(&g_logLock);
}

} // namespace efc
