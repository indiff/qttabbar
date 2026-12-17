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

namespace efc {

namespace {

constexpr const wchar_t* kSection = L"General";
constexpr int kMaxConsumers = 16;
constexpr size_t kMaxConsumerName = 96;

std::wstring ReadIniValue(const std::wstring& configPath, const wchar_t* key,
                          const wchar_t* defaultValue) {
    if (configPath.empty())
        return defaultValue ? std::wstring(defaultValue) : std::wstring();

    wchar_t buffer[2048];
    GetPrivateProfileStringW(kSection, key, defaultValue ? defaultValue : L"",
                             buffer, ARRAYSIZE(buffer), configPath.c_str());
    return std::wstring(buffer);
}

std::wstring TrimCopy(const std::wstring& value) {
    const wchar_t* whitespace = L" \t\r\n";
    size_t begin = value.find_first_not_of(whitespace);
    if (begin == std::wstring::npos)
        return std::wstring();
    size_t end = value.find_last_not_of(whitespace);
    return value.substr(begin, end - begin + 1);
}

int ParseLogLevel(const std::wstring& raw) {
    std::wstring value = TrimCopy(raw);
    if (value.empty())
        return kLogInfo;
    if (_wcsicmp(value.c_str(), L"off") == 0 || value == L"0")
        return kLogOff;
    if (_wcsicmp(value.c_str(), L"error") == 0 || value == L"1")
        return kLogError;
    if (_wcsicmp(value.c_str(), L"debug") == 0 || value == L"3")
        return kLogDebug;
    return kLogInfo;
}

} // namespace

std::vector<std::wstring> ParseList(const std::wstring& raw) {
    std::vector<std::wstring> items;
    size_t cursor = 0;
    while (cursor < raw.size() && items.size() < kMaxConsumers) {
        // Skip separators and padding.
        while (cursor < raw.size()) {
            wchar_t ch = raw[cursor];
            if (ch == L';' || ch == L',' || ch == L' ' || ch == L'\t')
                ++cursor;
            else
                break;
        }
        size_t begin = cursor;
        while (cursor < raw.size() && raw[cursor] != L';' && raw[cursor] != L',')
            ++cursor;

        std::wstring item = TrimCopy(raw.substr(begin, cursor - begin));
        if (item.empty())
            continue;
        if (item.size() > kMaxConsumerName)
            item.resize(kMaxConsumerName);
        items.push_back(item);
    }
    return items;
}

std::wstring JoinList(const std::vector<std::wstring>& items) {
    std::wstring joined;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i)
            joined.push_back(L';');
        joined.append(items[i]);
    }
    return joined;
}

bool LoadConfig(Config& config) {
    std::wstring configPath = ConfigPath();

    std::wstring consumers = ReadIniValue(
        configPath, L"FrameConsumers",
        L"MToolExtend.dll;FluentContextMenu.dll;ExplorerBlurMica.dll");
    config.frameConsumers = ParseList(consumers);
    if (config.frameConsumers.empty()) {
        config.frameConsumers.push_back(L"MToolExtend.dll");
        config.frameConsumers.push_back(L"FluentContextMenu.dll");
    }

    std::wstring allow = ReadIniValue(configPath, L"AllowDownload", L"1");
    config.allowDownload = !(allow == L"0" || _wcsicmp(allow.c_str(), L"false") == 0 ||
                             _wcsicmp(allow.c_str(), L"no") == 0);

    config.payloadSource = TrimCopy(ReadIniValue(configPath, L"PayloadSource", L""));

    config.downloadUrl = TrimCopy(ReadIniValue(configPath, L"DownloadUrl", DefaultDownloadUrl()));
    if (config.downloadUrl.empty())
        config.downloadUrl = DefaultDownloadUrl();

    config.expectedSha256 = TrimCopy(ReadIniValue(configPath, L"ExpectedSha256", DefaultSha256()));
    if (config.expectedSha256.empty())
        config.expectedSha256 = DefaultSha256();

    config.logLevel = ParseLogLevel(ReadIniValue(configPath, L"LogLevel", L"info"));
    return true;
}

bool SaveFrameConsumers(const std::wstring& configPath,
                        const std::vector<std::wstring>& consumers) {
    if (configPath.empty())
        return false;

    const wchar_t* slash = wcsrchr(configPath.c_str(), L'\\');
    if (slash && slash != configPath.c_str()) {
        EnsureDirectoryTree(configPath.substr(0, static_cast<size_t>(slash - configPath.c_str())));
    }

    std::wstring joined = JoinList(consumers);
    return WritePrivateProfileStringW(kSection, L"FrameConsumers", joined.c_str(),
                                      configPath.c_str()) != FALSE;
}

} // namespace efc
