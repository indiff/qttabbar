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
#include <strsafe.h>

#include <memory>
#include <stdlib.h>

namespace {

constexpr wchar_t kWindowClass[] = L"QTTabBar.EFCompat.ControlPanel";
constexpr int kEfCompatIconResource = 101;
constexpr int kInstallButton = 101;
constexpr int kUninstallButton = 102;
constexpr int kInjectButton = 103;
constexpr int kWatchOnceButton = 104;
constexpr int kStartWatchdogButton = 105;
constexpr int kStopWatchdogButton = 106;
constexpr int kStatusButton = 107;
constexpr int kRestartButton = 108;
constexpr int kExitButton = 109;
constexpr int kNoDownloadCheck = 201;
constexpr int kRestartAfterInstallCheck = 202;
constexpr int kConsumersEdit = 203;
constexpr int kSourceEdit = 204;
constexpr int kTimeoutEdit = 205;
constexpr int kStatusText = 206;
constexpr int kLogEdit = 207;
constexpr int kMonitorCheck = 208;
constexpr int kExitInstruction = 209;
constexpr int kStartupCheck = 210;
constexpr int kHeaderText = 301;
constexpr int kOptionsGroup = 302;
constexpr int kConsumersLabel = 305;
constexpr int kSourceLabel = 306;
constexpr int kTimeoutLabel = 307;
constexpr UINT kCompleteMessage = WM_APP + 2;
constexpr UINT kExpandMenu = 401;
constexpr UINT kEnglishMenu = 402;
constexpr UINT kChineseMenu = 403;
constexpr UINT kTrayOpenMenu = 404;
constexpr UINT kTrayMonitorMenu = 405;
constexpr UINT kTrayExitMenu = 406;
constexpr UINT kTrayStartupMenu = 407;
constexpr UINT kTrayIconMessage = WM_APP + 3;
constexpr UINT kShowWindowMessage = WM_APP + 4;
constexpr UINT kStartupActionMessage = WM_APP + 5;
constexpr UINT kTrayIconId = 1;
constexpr UINT_PTR kTrayRetryTimer = 1;
constexpr int kTrayRetryLimit = 10;

enum class UiLanguage { English, Chinese };

struct GuiState {
	HWND window = nullptr;
	HWND status = nullptr;
	HWND log = nullptr;
	HMENU languageMenu = nullptr;
	UINT taskbarCreatedMessage = 0;
	bool busy = false;
	bool expanded = false;
	bool startupMode = false;
	bool trayAdded = false;
	int trayRetryCount = 0;
	bool messageFiltersReady = true;
	UiLanguage language = UiLanguage::English;
};

struct ActionContext {
	HWND window = nullptr;
	int action = 0;
	bool noDownload = false;
	bool restart = false;
	bool monitorEnabled = false;
	bool startupEnabled = false;
	int timeoutSeconds = 30;
	std::wstring consumers;
	std::wstring source;
};

struct ActionResult {
	int action = 0;
	int exitCode = 0;
};

GuiState* gState = nullptr;

HWND AddControl(HWND parent, const wchar_t* className, const wchar_t* text,
				DWORD style, int x, int y, int width, int height, int id = 0) {
	HWND control = CreateWindowExW(0, className, text, WS_CHILD | style,
								  x, y, width, height, parent,
								  id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
								  GetModuleHandleW(nullptr), nullptr);
	if (control)
		SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
	return control;
}

std::wstring WindowText(HWND control) {
	int length = GetWindowTextLengthW(control);
	if (length <= 0)
		return std::wstring();
	std::wstring text(static_cast<size_t>(length) + 1, L'\0');
	GetWindowTextW(control, &text[0], length + 1);
	text.resize(static_cast<size_t>(length));
	return text;
}

bool IsChinese() {
	return gState && gState->language == UiLanguage::Chinese;
}

const wchar_t* ActionName(int action) {
	bool chinese = IsChinese();
	switch (action) {
	case kInstallButton: return chinese ? L"安装/启用 EFCompat" : L"Install / enable EFCompat";
	case kUninstallButton: return chinese ? L"卸载 EFCompat" : L"Remove EFCompat";
	case kInjectButton: return chinese ? L"注入到 Explorer" : L"Inject into Explorer";
	case kWatchOnceButton: return chinese ? L"监看一次" : L"Watch once";
	case kStartWatchdogButton: return chinese ? L"启动监视程序" : L"Start watchdog";
	case kStopWatchdogButton: return chinese ? L"停止监视程序" : L"Stop watchdog";
	case kStatusButton: return chinese ? L"刷新状态" : L"Refresh status";
	case kRestartButton: return chinese ? L"重启 Explorer" : L"Restart Explorer";
	case kMonitorCheck: return chinese ? L"监控新 Explorer 进程" : L"Monitor new Explorer processes";
	case kStartupCheck: return chinese ? L"开机启动" : L"Start with Windows";
	default: return chinese ? L"EFCompat 操作" : L"EFCompat action";
	}
}

void AppendLog(const std::wstring& text) {
	if (!gState || !gState->log)
		return;
	SendMessageW(gState->log, EM_SETSEL, static_cast<WPARAM>(-1), static_cast<LPARAM>(-1));
	SendMessageW(gState->log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text.c_str()));
	SendMessageW(gState->log, EM_SCROLLCARET, 0, 0);
}

DWORD WINAPI RunAction(LPVOID parameter) {
	std::unique_ptr<ActionContext> context(static_cast<ActionContext*>(parameter));
	Options options;
	options.noDownload = context->noDownload;
	options.restart = context->restart;
	options.timeoutSeconds = context->timeoutSeconds;
	options.consumers = context->consumers;
	options.source = context->source;

	int result = 1;
	switch (context->action) {
	case kInstallButton:
		options.command = L"install";
		result = RunInstall(options);
		break;
	case kUninstallButton:
		options.command = L"uninstall";
		result = RunUninstall(options);
		break;
	case kInjectButton:
		options.command = L"inject";
		result = RunInject(options);
		break;
	case kWatchOnceButton:
		options.command = L"watch";
		options.once = true;
		result = RunWatch(options);
		break;
	case kStartWatchdogButton:
	case kStopWatchdogButton:
	case kMonitorCheck: {
		bool enabled = context->action == kStartWatchdogButton ||
			(context->action == kMonitorCheck && context->monitorEnabled);
		std::wstring error;
		result = SetMonitoringEnabled(enabled, &error) ? 0 : 1;
		if (result != 0)
			OutLine(L"Could not update Explorer monitoring: " + error);
		break;
	}
	case kStartupCheck: {
		std::wstring error;
		result = SetStartupEnabled(context->startupEnabled, &error) ? 0 : 1;
		if (result != 0)
			OutLine(L"Could not update Windows startup: " + error);
		break;
	}
	case kStatusButton:
		options.command = L"status";
		result = RunStatus(options);
		break;
	case kRestartButton:
		options.command = L"restart";
		result = RunRestart(options);
		break;
	}

	ActionResult* completion = new ActionResult{context->action, result};
	if (!PostMessageW(context->window, kCompleteMessage, 0,
					  reinterpret_cast<LPARAM>(completion)))
		delete completion;
	return 0;
}

void SetActionsEnabled(bool enabled) {
	const int actions[] = {kInstallButton, kUninstallButton, kInjectButton, kWatchOnceButton,
						   kStartWatchdogButton, kStopWatchdogButton, kStatusButton,
						   kRestartButton, kMonitorCheck, kStartupCheck, kExitButton};
	for (int id : actions)
		EnableWindow(GetDlgItem(gState->window, id), enabled);
}

void SetVisible(int id, bool visible) {
	HWND control = GetDlgItem(gState->window, id);
	if (control)
		ShowWindow(control, visible ? SW_SHOW : SW_HIDE);
}

void ApplyLayout() {
	const int controls[] = {kUninstallButton, kInjectButton, kWatchOnceButton,
							kStartWatchdogButton, kStopWatchdogButton, kStatusButton,
							kNoDownloadCheck, kRestartAfterInstallCheck, kConsumersEdit,
							kSourceEdit, kTimeoutEdit, kStatusText, kHeaderText,
							kOptionsGroup, kConsumersLabel, kSourceLabel, kTimeoutLabel};
	for (int id : controls)
		SetVisible(id, gState->expanded);
	SetVisible(kInstallButton, true);
	SetVisible(kRestartButton, true);
	SetVisible(kMonitorCheck, true);
	SetVisible(kStartupCheck, true);
	SetVisible(kLogEdit, true);
	SetVisible(kExitInstruction, true);
	SetVisible(kExitButton, true);

	SetWindowPos(gState->window, nullptr, 0, 0, gState->expanded ? 900 : 650,
				 gState->expanded ? 760 : 460, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	RECT client{};
	GetClientRect(gState->window, &client);
	int width = client.right;

	if (gState->expanded) {
		const int x[] = {18, 234, 450, 666};
		SetWindowPos(GetDlgItem(gState->window, kOptionsGroup), nullptr, 18, 43, 850, 145, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kMonitorCheck), nullptr, 32, 158, 600, 22, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kStartupCheck), nullptr, 650, 158, 200, 22, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kInstallButton), nullptr, x[0], 198, 202, 32, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kUninstallButton), nullptr, x[1], 198, 202, 32, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kInjectButton), nullptr, x[2], 198, 202, 32, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kWatchOnceButton), nullptr, x[3], 198, 202, 32, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kStartWatchdogButton), nullptr, x[0], 238, 202, 32, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kStopWatchdogButton), nullptr, x[1], 238, 202, 32, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kStatusButton), nullptr, x[2], 238, 202, 32, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kRestartButton), nullptr, x[3], 238, 202, 32, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kTimeoutLabel), nullptr, 18, 280, 170, 20, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kTimeoutEdit), nullptr, 190, 276, 70, 23, SWP_NOZORDER);
		SetWindowPos(gState->status, nullptr, 280, 278, 580, 22, SWP_NOZORDER);
		SetWindowPos(gState->log, nullptr, 18, 314, width - 36, client.bottom - 426, SWP_NOZORDER);
	} else {
		int buttonWidth = (width - 54) / 2;
		SetWindowPos(GetDlgItem(gState->window, kOptionsGroup), nullptr, 18, 43, 850, 124, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kInstallButton), nullptr, 18, 18,
					 buttonWidth, 34, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kRestartButton), nullptr, 36 + buttonWidth,
					 18, buttonWidth, 34, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kMonitorCheck), nullptr, 18, 64, width - 36, 22, SWP_NOZORDER);
		SetWindowPos(GetDlgItem(gState->window, kStartupCheck), nullptr, 18, 86, width - 36, 22, SWP_NOZORDER);
		SetWindowPos(gState->log, nullptr, 18, 116, width - 36, client.bottom - 228, SWP_NOZORDER);
	}

	SetWindowPos(GetDlgItem(gState->window, kExitInstruction), nullptr, 18,
				 client.bottom - 82, width - 36, 20, SWP_NOZORDER);
	SetWindowPos(GetDlgItem(gState->window, kExitButton), nullptr, width - 228,
				 client.bottom - 55, 210, 30, SWP_NOZORDER);
}

void UpdateLanguage() {
	bool chinese = IsChinese();
	SetWindowTextW(gState->window, L"QTTabBar EFCompat");
	SetWindowTextW(GetDlgItem(gState->window, kInstallButton),
				   chinese ? L"安装/启用 EFCompat" : L"Install / enable EFCompat");
	SetWindowTextW(GetDlgItem(gState->window, kRestartButton),
				   chinese ? L"重启 Explorer" : L"Restart Explorer");
	SetWindowTextW(GetDlgItem(gState->window, kExitButton),
				   chinese ? L"退出结束安装" : L"Exit to finish installation");
	SetWindowTextW(GetDlgItem(gState->window, kExitInstruction),
				   chinese ? L"安装必须点击退出可以结束。" :
							 L"Click the Exit button to finish the installation.");
	SetWindowTextW(GetDlgItem(gState->window, kUninstallButton), chinese ? L"卸载" : L"Remove");
	SetWindowTextW(GetDlgItem(gState->window, kInjectButton), chinese ? L"立即注入" : L"Inject now");
	SetWindowTextW(GetDlgItem(gState->window, kWatchOnceButton), chinese ? L"监看一次" : L"Watch once");
	SetWindowTextW(GetDlgItem(gState->window, kStartWatchdogButton), chinese ? L"启动监视程序" : L"Start watchdog");
	SetWindowTextW(GetDlgItem(gState->window, kStopWatchdogButton), chinese ? L"停止监视程序" : L"Stop watchdog");
	SetWindowTextW(GetDlgItem(gState->window, kStatusButton), chinese ? L"刷新状态" : L"Refresh status");
	SetWindowTextW(GetDlgItem(gState->window, kHeaderText),
				   chinese ? L"EFCompat 控制面板：执行操作并查看结果。" :
							 L"EFCompat control panel - run and verify operations.");
	SetWindowTextW(GetDlgItem(gState->window, kOptionsGroup), chinese ? L"安装选项" : L"Install options");
	SetWindowTextW(GetDlgItem(gState->window, kNoDownloadCheck),
				   chinese ? L"仅使用本地文件（不下载）" : L"Use local payload only (do not download)");
	SetWindowTextW(GetDlgItem(gState->window, kRestartAfterInstallCheck),
				   chinese ? L"安装后重启 Explorer" : L"Restart Explorer after install");
	SetWindowTextW(GetDlgItem(gState->window, kConsumersLabel),
				   chinese ? L"Frame consumer DLL（可选）：" : L"Frame consumer DLLs (optional):");
	SetWindowTextW(GetDlgItem(gState->window, kSourceLabel),
				   chinese ? L"本地 payload 文件（可选）：" : L"Local payload file (optional):");
	SetWindowTextW(GetDlgItem(gState->window, kTimeoutLabel),
				   chinese ? L"监看超时（秒）：" : L"Watch timeout (seconds):");
	SetWindowTextW(GetDlgItem(gState->window, kMonitorCheck),
				   chinese ? L"监控新启动的 Explorer，并在未注入时自动注入" :
							 L"Monitor new Explorer processes and inject EFCompat automatically");
	SetWindowTextW(GetDlgItem(gState->window, kStartupCheck),
				   chinese ? L"开机启动" : L"Start with Windows");
	HMENU mainMenu = GetMenu(gState->window);
	HMENU viewMenu = GetSubMenu(mainMenu, 0);
	ModifyMenuW(viewMenu, 0, MF_BYPOSITION | MF_STRING, kExpandMenu,
				gState->expanded ? (chinese ? L"精简视图" : L"Compact view") :
								   (chinese ? L"展开高级选项" : L"Show advanced options"));
	ModifyMenuW(mainMenu, 0, MF_BYPOSITION | MF_POPUP,
				reinterpret_cast<UINT_PTR>(viewMenu), chinese ? L"视图" : L"View");
	ModifyMenuW(mainMenu, 1, MF_BYPOSITION | MF_POPUP,
				reinterpret_cast<UINT_PTR>(gState->languageMenu), chinese ? L"语言" : L"Language");
	CheckMenuRadioItem(gState->languageMenu, kEnglishMenu, kChineseMenu,
					   chinese ? kChineseMenu : kEnglishMenu, MF_BYCOMMAND);
	DrawMenuBar(gState->window);
}

void BeginAction(HWND window, int action) {
	if (gState->busy)
		return;

	auto context = std::make_unique<ActionContext>();
	context->window = window;
	context->action = action;
	context->noDownload = SendDlgItemMessageW(window, kNoDownloadCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
	context->restart = SendDlgItemMessageW(window, kRestartAfterInstallCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
	context->monitorEnabled = SendDlgItemMessageW(window, kMonitorCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
	context->startupEnabled = SendDlgItemMessageW(window, kStartupCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
	context->consumers = WindowText(GetDlgItem(window, kConsumersEdit));
	context->source = WindowText(GetDlgItem(window, kSourceEdit));
	std::wstring timeout = WindowText(GetDlgItem(window, kTimeoutEdit));
	if (!timeout.empty()) {
		int parsedTimeout = _wtoi(timeout.c_str());
		if (parsedTimeout > 0)
			context->timeoutSeconds = parsedTimeout;
	}

	gState->busy = true;
	SetActionsEnabled(false);
	std::wstring running = ActionName(action);
	running += IsChinese() ? L"：正在执行..." : L" is running...";
	SetWindowTextW(gState->status, running.c_str());
	AppendLog(L"\r\n=== " + std::wstring(ActionName(action)) + L" ===\r\n");

	HANDLE thread = CreateThread(nullptr, 0, RunAction, context.get(), 0, nullptr);
	if (!thread) {
		gState->busy = false;
		SetActionsEnabled(true);
		std::wstring error = IsChinese() ? L"无法启动操作：" : L"Could not start the operation: ";
		error += FormatWin32Error(GetLastError());
		SetWindowTextW(gState->status, error.c_str());
		AppendLog(error + L"\r\n");
		return;
	}
	context.release();
	CloseHandle(thread);
}

void CreateControls(HWND window) {
	AddControl(window, L"STATIC", L"", SS_LEFT, 18, 14, 850, 24, kHeaderText);
	AddControl(window, L"BUTTON", L"", BS_GROUPBOX, 18, 43, 850, 124, kOptionsGroup);
	AddControl(window, L"BUTTON", L"", BS_AUTOCHECKBOX, 32, 64, 330, 22, kNoDownloadCheck);
	AddControl(window, L"BUTTON", L"", BS_AUTOCHECKBOX, 375, 64, 300, 22, kRestartAfterInstallCheck);
	AddControl(window, L"BUTTON", L"", BS_AUTOCHECKBOX, 18, 64, 600, 22, kMonitorCheck);
	AddControl(window, L"BUTTON", L"", BS_AUTOCHECKBOX, 18, 86, 600, 22, kStartupCheck);
	SendDlgItemMessageW(window, kNoDownloadCheck, BM_SETCHECK, BST_CHECKED, 0);
	SendDlgItemMessageW(window, kMonitorCheck, BM_SETCHECK,
						IsMonitoringEnabled() ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessageW(window, kStartupCheck, BM_SETCHECK,
						IsStartupEnabled() ? BST_CHECKED : BST_UNCHECKED, 0);
	AddControl(window, L"STATIC", L"", SS_LEFT, 32, 94, 225, 20, kConsumersLabel);
	AddControl(window, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 257, 91, 590, 23, kConsumersEdit);
	AddControl(window, L"STATIC", L"", SS_LEFT, 32, 126, 225, 20, kSourceLabel);
	AddControl(window, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 257, 123, 590, 23, kSourceEdit);

	const int x[] = {18, 234, 450, 666};
	AddControl(window, L"BUTTON", L"", BS_PUSHBUTTON, x[0], 198, 202, 32, kInstallButton);
	AddControl(window, L"BUTTON", L"", BS_PUSHBUTTON, x[1], 198, 202, 32, kUninstallButton);
	AddControl(window, L"BUTTON", L"", BS_PUSHBUTTON, x[2], 198, 202, 32, kInjectButton);
	AddControl(window, L"BUTTON", L"", BS_PUSHBUTTON, x[3], 198, 202, 32, kWatchOnceButton);
	AddControl(window, L"BUTTON", L"", BS_PUSHBUTTON, x[0], 238, 202, 32, kStartWatchdogButton);
	AddControl(window, L"BUTTON", L"", BS_PUSHBUTTON, x[1], 238, 202, 32, kStopWatchdogButton);
	AddControl(window, L"BUTTON", L"", BS_PUSHBUTTON, x[2], 238, 202, 32, kStatusButton);
	AddControl(window, L"BUTTON", L"", BS_PUSHBUTTON, x[3], 238, 202, 32, kRestartButton);
	AddControl(window, L"STATIC", L"", SS_LEFT, 18, 280, 170, 20, kTimeoutLabel);
	AddControl(window, L"EDIT", L"30", WS_BORDER | ES_AUTOHSCROLL | ES_NUMBER, 190, 276, 70, 23, kTimeoutEdit);

	gState->status = AddControl(window, L"STATIC", L"", SS_LEFT, 280, 278, 580, 22, kStatusText);
	gState->log = AddControl(window, L"EDIT", L"", WS_BORDER | ES_MULTILINE | ES_READONLY |
							 ES_AUTOVSCROLL | WS_VSCROLL | WS_HSCROLL,
							 18, 292, 850, 335, kLogEdit);
	AddControl(window, L"STATIC", L"", SS_LEFT, 18, 0, 850, 20, kExitInstruction);
	AddControl(window, L"BUTTON", L"", BS_PUSHBUTTON, 0, 0, 210, 30, kExitButton);
	UpdateLanguage();
	ApplyLayout();
}

HMENU CreateMainMenu() {
	HMENU mainMenu = CreateMenu();
	HMENU viewMenu = CreatePopupMenu();
	gState->languageMenu = CreatePopupMenu();
	if (!mainMenu || !viewMenu || !gState->languageMenu)
		return nullptr;

	AppendMenuW(viewMenu, MF_STRING, kExpandMenu,
				gState->language == UiLanguage::Chinese ? L"展开高级选项" : L"Show advanced options");
	AppendMenuW(gState->languageMenu, MF_STRING, kEnglishMenu, L"English");
	AppendMenuW(gState->languageMenu, MF_STRING, kChineseMenu, L"简体中文");
	AppendMenuW(mainMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(viewMenu),
				gState->language == UiLanguage::Chinese ? L"视图" : L"View");
	AppendMenuW(mainMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(gState->languageMenu),
				gState->language == UiLanguage::Chinese ? L"语言" : L"Language");
	return mainMenu;
}

bool AddTrayIcon(HWND window) {
	NOTIFYICONDATAW icon{};
	icon.cbSize = sizeof(icon);
	icon.hWnd = window;
	icon.uID = kTrayIconId;
	icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
	icon.uCallbackMessage = kTrayIconMessage;
	icon.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kEfCompatIconResource));
	StringCchCopyW(icon.szTip, ARRAYSIZE(icon.szTip), kProductName);
	return Shell_NotifyIconW(NIM_ADD, &icon) != FALSE;
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
	if (gState && gState->taskbarCreatedMessage && message == gState->taskbarCreatedMessage) {
		gState->trayAdded = AddTrayIcon(window);
		gState->trayRetryCount = 0;
		if (gState->trayAdded)
			KillTimer(window, kTrayRetryTimer);
		else
			SetTimer(window, kTrayRetryTimer, 1000, nullptr);
		return 0;
	}

	switch (message) {
	case WM_CREATE: {
		gState->window = window;
		CHANGEFILTERSTRUCT filter{};
		filter.cbSize = sizeof(filter);
		gState->messageFiltersReady =
			ChangeWindowMessageFilterEx(window, kShowWindowMessage, MSGFLT_ALLOW, &filter) != FALSE;
		gState->messageFiltersReady =
			ChangeWindowMessageFilterEx(window, kStartupActionMessage, MSGFLT_ALLOW, &filter) != FALSE &&
			gState->messageFiltersReady;
		gState->messageFiltersReady =
			ChangeWindowMessageFilterEx(window, kTrayIconMessage, MSGFLT_ALLOW, &filter) != FALSE &&
			gState->messageFiltersReady;
		if (gState->taskbarCreatedMessage) {
			gState->messageFiltersReady =
				ChangeWindowMessageFilterEx(window, gState->taskbarCreatedMessage,
										   MSGFLT_ALLOW, &filter) != FALSE &&
				gState->messageFiltersReady;
		}
		CreateControls(window);
		SetOutputWindow(window);
		return 0;
	}
	case WM_TIMER:
		if (wParam == kTrayRetryTimer) {
			if (AddTrayIcon(window)) {
				gState->trayAdded = true;
				gState->trayRetryCount = 0;
				KillTimer(window, kTrayRetryTimer);
			} else if (++gState->trayRetryCount >= kTrayRetryLimit) {
				KillTimer(window, kTrayRetryTimer);
				SetWindowTextW(gState->status, IsChinese()
					? L"无法创建通知区域图标，请稍后从 EFCompat 窗口重试。"
					: L"Could not add the notification-area icon. Please retry from EFCompat.");
			}
			return 0;
		}
		break;
	case kGuiOutputMessage: {
		std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lParam));
		if (text)
			AppendLog(*text);
		return 0;
	}
	case kCompleteMessage: {
		std::unique_ptr<ActionResult> result(reinterpret_cast<ActionResult*>(lParam));
		if (!result)
			return 0;
		gState->busy = false;
		SetActionsEnabled(true);
		bool continueStartup = gState->startupMode && result->action == kInstallButton;
		if (continueStartup)
			gState->startupMode = false;
		std::wstring summary = ActionName(result->action);
		if (result->action == kMonitorCheck || result->action == kStartWatchdogButton ||
			result->action == kStopWatchdogButton) {
			SendDlgItemMessageW(window, kMonitorCheck, BM_SETCHECK,
								IsMonitoringEnabled() ? BST_CHECKED : BST_UNCHECKED, 0);
		}
		if (result->action == kStartupCheck)
			SendDlgItemMessageW(window, kStartupCheck, BM_SETCHECK,
								IsStartupEnabled() ? BST_CHECKED : BST_UNCHECKED, 0);
		if (result->exitCode == 0) {
			summary += IsChinese() ? L"：执行成功（退出代码 0）。" :
									L": completed successfully (exit code 0).";
		} else {
			summary += IsChinese()
				? Format(L"：执行失败（退出代码 %d），请查看下方日志。", result->exitCode)
				: Format(L": failed (exit code %d). See details below.", result->exitCode);
		}
		SetWindowTextW(gState->status, summary.c_str());
		AppendLog(L"\r\n" + summary + L"\r\n");
		if (continueStartup && result->exitCode == 0)
			BeginAction(window, kRestartButton);
		return 0;
	}
	case kStartupActionMessage:
		if (!gState->busy) {
			gState->startupMode = true;
			ShowWindow(window, SW_HIDE);
			BeginAction(window, kInstallButton);
		}
		return 0;
	case WM_COMMAND:
		if (HIWORD(wParam) == 0) {
			switch (LOWORD(wParam)) {
			case kExpandMenu:
				gState->expanded = !gState->expanded;
				UpdateLanguage();
				ApplyLayout();
				return 0;
			case kEnglishMenu:
				gState->language = UiLanguage::English;
				UpdateLanguage();
				return 0;
			case kChineseMenu:
				gState->language = UiLanguage::Chinese;
				UpdateLanguage();
				return 0;
			case kTrayOpenMenu:
				ShowWindow(window, SW_RESTORE);
				SetForegroundWindow(window);
				return 0;
			case kTrayMonitorMenu: {
				if (gState->busy) {
					MessageBoxW(window, IsChinese() ? L"当前操作尚未完成，请稍候。" :
												L"Please wait for the current operation to finish.",
								kProductName, MB_OK | MB_ICONINFORMATION);
					return 0;
				}
				LRESULT check = SendDlgItemMessageW(window, kMonitorCheck, BM_GETCHECK, 0, 0);
				SendDlgItemMessageW(window, kMonitorCheck, BM_SETCHECK,
									check == BST_CHECKED ? BST_UNCHECKED : BST_CHECKED, 0);
				BeginAction(window, kMonitorCheck);
				return 0;
			}
			case kTrayStartupMenu: {
				if (gState->busy) {
					MessageBoxW(window, IsChinese() ? L"当前操作尚未完成，请稍候。" :
												L"Please wait for the current operation to finish.",
								kProductName, MB_OK | MB_ICONINFORMATION);
					return 0;
				}
				LRESULT check = SendDlgItemMessageW(window, kStartupCheck, BM_GETCHECK, 0, 0);
				SendDlgItemMessageW(window, kStartupCheck, BM_SETCHECK,
									check == BST_CHECKED ? BST_UNCHECKED : BST_CHECKED, 0);
				BeginAction(window, kStartupCheck);
				return 0;
			}
			case kTrayExitMenu:
				if (gState->busy) {
					MessageBoxW(window, IsChinese() ? L"当前操作尚未完成，请稍候。" :
													L"Please wait for the current operation to finish.",
								kProductName, MB_OK | MB_ICONINFORMATION);
					return 0;
				}
				DestroyWindow(window);
				return 0;
			}
		}
		if (HIWORD(wParam) == BN_CLICKED) {
			switch (LOWORD(wParam)) {
			case kInstallButton:
			case kUninstallButton:
			case kInjectButton:
			case kWatchOnceButton:
			case kStartWatchdogButton:
			case kStopWatchdogButton:
			case kStatusButton:
			case kRestartButton:
			case kMonitorCheck:
			case kStartupCheck:
				BeginAction(window, LOWORD(wParam));
				break;
			case kExitButton:
				if (gState->busy) {
					MessageBoxW(window, IsChinese() ? L"当前操作尚未完成，请稍候。" :
												L"Please wait for the current operation to finish.",
								kProductName, MB_OK | MB_ICONINFORMATION);
					return 0;
				}
				DestroyWindow(window);
				return 0;
			}
		}
		return 0;
	case kShowWindowMessage:
		ShowWindow(window, SW_RESTORE);
		SetForegroundWindow(window);
		return 0;
	case kTrayIconMessage:
		if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
			ShowWindow(window, SW_RESTORE);
			SetForegroundWindow(window);
		} else if (lParam == WM_RBUTTONUP) {
			POINT point{};
			GetCursorPos(&point);
			HMENU menu = CreatePopupMenu();
			if (menu) {
				AppendMenuW(menu, MF_STRING, kTrayOpenMenu, IsChinese() ? L"打开 EFCompat" : L"Open EFCompat");
				AppendMenuW(menu, MF_STRING | (IsMonitoringEnabled() ? MF_CHECKED : MF_UNCHECKED),
							kTrayMonitorMenu, IsChinese() ? L"监控并自动注入新 Explorer" :
													L"Monitor and inject new Explorer processes");
				AppendMenuW(menu, MF_STRING | (IsStartupEnabled() ? MF_CHECKED : MF_UNCHECKED),
							kTrayStartupMenu, IsChinese() ? L"开机启动（启动后安装并重启 Explorer）" :
													L"Start with Windows (install and restart Explorer)");
				AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
				AppendMenuW(menu, MF_STRING, kTrayExitMenu, IsChinese() ? L"退出" : L"Exit");
				SetForegroundWindow(window);
				TrackPopupMenu(menu, TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
				DestroyMenu(menu);
				PostMessageW(window, WM_NULL, 0, 0);
			}
		}
		return 0;
	case WM_CLOSE:
		if (gState->busy) {
			MessageBoxW(window,
						IsChinese() ? L"当前操作尚未完成，请稍候。" :
									  L"Please wait for the current operation to finish.",
						kProductName, MB_OK | MB_ICONINFORMATION);
			return 0;
		}
		if (gState->trayAdded) {
			ShowWindow(window, SW_HIDE);
			return 0;
		}
		DestroyWindow(window);
		return 0;
	case WM_DESTROY:
		if (gState->trayAdded) {
			NOTIFYICONDATAW icon{};
			icon.cbSize = sizeof(icon);
			icon.hWnd = window;
			icon.uID = kTrayIconId;
			Shell_NotifyIconW(NIM_DELETE, &icon);
			gState->trayAdded = false;
		}
		SetOutputWindow(nullptr);
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace

int RunGui(bool startupMode) {
	HWND existingWindow = FindWindowW(kWindowClass, nullptr);
	if (existingWindow) {
		SendMessageW(existingWindow, startupMode ? kStartupActionMessage : kShowWindowMessage, 0, 0);
		return 0;
	}

	if (!IsElevated()) {
		int result = RelaunchElevated(startupMode ? L"gui /startup" : L"gui");
		if (result < 0) {
			MessageBoxW(nullptr,
						PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE
							? L"管理 Explorer 需要管理员权限。"
							: L"EFCompat needs administrator rights to manage Explorer.",
						kProductName, MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
			return 5;
		}
		return result;
	}

	HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSW windowClass{};
	windowClass.lpfnWndProc = WindowProc;
	windowClass.hInstance = instance;
	windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(kEfCompatIconResource));
	windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
	windowClass.lpszClassName = kWindowClass;
	if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
		MessageBoxW(nullptr, L"Could not register the EFCompat window class.",
					kProductName, MB_OK | MB_ICONERROR);
		return 1;
	}

	GuiState state;
	state.startupMode = startupMode;
	state.language = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE
		? UiLanguage::Chinese : UiLanguage::English;
	state.taskbarCreatedMessage = RegisterWindowMessageW(L"TaskbarCreated");
	gState = &state;
	HMENU mainMenu = CreateMainMenu();
	if (!mainMenu) {
		gState = nullptr;
		MessageBoxW(nullptr, L"Could not create the EFCompat menus.",
					kProductName, MB_OK | MB_ICONERROR);
		return 1;
	}
	HWND window = CreateWindowExW(0, kWindowClass, kProductName,
								  WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
								  650, 460, nullptr, mainMenu, instance, nullptr);
	if (!window) {
		DestroyMenu(mainMenu);
		gState = nullptr;
		MessageBoxW(nullptr, L"Could not create the EFCompat control panel.",
					kProductName, MB_OK | MB_ICONERROR);
		return 1;
	}

	if (!state.messageFiltersReady) {
		MessageBoxW(window, L"Some notification-area or window activation messages could not be enabled. "
					L"Reopening EFCompat from a lower-integrity process may not work.",
					kProductName, MB_OK | MB_ICONWARNING);
	}

	// Setup can launch EFCompat before Explorer's notification area is ready.
	state.trayAdded = AddTrayIcon(window);
	if (!state.trayAdded)
		SetTimer(window, kTrayRetryTimer, 1000, nullptr);

	if (startupMode) {
		ShowWindow(window, SW_HIDE);
		PostMessageW(window, kStartupActionMessage, 0, 0);
	} else {
		ShowWindow(window, SW_SHOWNORMAL);
	}
	UpdateWindow(window);
	MSG message{};
	while (GetMessageW(&message, nullptr, 0, 0) > 0) {
		TranslateMessage(&message);
		DispatchMessageW(&message);
	}
	DestroyMenu(mainMenu);
	gState = nullptr;
	return static_cast<int>(message.wParam);
}
