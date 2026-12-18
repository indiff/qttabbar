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

#include <shellapi.h>
#include <stdlib.h>
#include <strsafe.h>
#include <wctype.h>

#include <string>
#include <vector>

namespace {

std::wstring ToLower(std::wstring value) {
    for (auto& ch : value)
        ch = static_cast<wchar_t>(towlower(ch));
    return value;
}

std::wstring TrimFlagPrefix(const std::wstring& argument) {
    if (argument.rfind(L"--", 0) == 0)
        return argument.substr(2);
    if (argument.rfind(L"/", 0) == 0)
        return argument.substr(1);
    if (argument.rfind(L"-", 0) == 0)
        return argument.substr(1);
    return argument;
}

std::wstring QuoteArgument(const std::wstring& argument) {
    if (argument.find(L' ') == std::wstring::npos &&
        argument.find(L'\t') == std::wstring::npos) {
        return argument;
    }
    return L"\"" + argument + L"\"";
}

bool ParseOptions(int argc, wchar_t** argv, Options& options) {
    if (argc < 2)
        return false;

    options.command = ToLower(TrimFlagPrefix(argv[1]));

    for (int i = 2; i < argc; ++i) {
        std::wstring raw = argv[i];
        std::wstring flag = ToLower(TrimFlagPrefix(raw));

        if (flag == L"quiet" || flag == L"q" || flag == L"silent") {
            options.quiet = true;
        } else if (flag == L"gui") {
            options.gui = true;
        } else if (flag == L"no-download") {
            options.noDownload = true;
        } else if (flag == L"restart") {
            options.restart = true;
        } else if (flag == L"once") {
            options.once = true;
        } else if (flag == L"force") {
            options.force = true;
        } else if (flag == L"startup") {
            options.startup = true;
        } else if (flag.rfind(L"timeout:", 0) == 0) {
            options.timeoutSeconds = _wtoi(flag.c_str() + 8);
            if (options.timeoutSeconds <= 0)
                options.timeoutSeconds = 30;
        } else if (flag.rfind(L"consumers:", 0) == 0) {
            options.consumers = raw.substr(raw.find(L':') + 1);
        } else if (flag.rfind(L"source:", 0) == 0) {
            options.source = raw.substr(raw.find(L':') + 1);
        } else {
            options.arguments.push_back(raw);
        }
    }
    return true;
}

bool NeedsElevation(const std::wstring& command) {
    return command == L"install" || command == L"uninstall" || command == L"restart" ||
           command == L"inject";
}

} // namespace

int RunCommandLine(int argc, wchar_t** argv) {
    if (argc == 1)
        return RunGui();

    Options options;
    if (!ParseOptions(argc, argv, options)) {
        PrintUsage();
        return 1;
    }

    if (options.command == L"gui")
        return RunGui(options.startup);

    if (options.command == L"help" || options.command == L"?") {
        PrintUsage();
        return 0;
    }

    if (NeedsElevation(options.command) && !IsElevated()) {
        std::wstring parameters;
        for (int i = 1; i < argc; ++i) {
            if (!parameters.empty())
                parameters.push_back(L' ');
            parameters.append(QuoteArgument(argv[i]));
        }

        int code = RelaunchElevated(parameters);
        return code < 0 ? 5 : code;
    }

    if (options.command == L"install")
        return RunInstall(options);
    if (options.command == L"uninstall")
        return RunUninstall(options);
    if (options.command == L"inject")
        return RunInject(options);
    if (options.command == L"watch")
        return RunWatch(options);
    if (options.command == L"status")
        return RunStatus(options);
    if (options.command == L"restart")
        return RunRestart(options);

    OutLine(L"Unknown command: " + options.command);
    PrintUsage();
    return 1;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    HANDLE inheritedOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE inheritedError = GetStdHandle(STD_ERROR_HANDLE);
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return 1;

    bool guiCommand = argc == 1 || ToLower(TrimFlagPrefix(argv[1])) == L"gui";
    if (!guiCommand && AttachConsole(ATTACH_PARENT_PROCESS)) {
        if (inheritedOutput && inheritedOutput != INVALID_HANDLE_VALUE)
            SetStdHandle(STD_OUTPUT_HANDLE, inheritedOutput);
        if (inheritedError && inheritedError != INVALID_HANDLE_VALUE)
            SetStdHandle(STD_ERROR_HANDLE, inheritedError);
    }

    int result = RunCommandLine(argc, argv);
    LocalFree(argv);
    return result;
}
