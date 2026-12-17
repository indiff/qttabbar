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

#pragma once

#include <windows.h>

// Exported ABI of efcompatcore.dll.
// Keep the numeric values in sync with efc::Result in efc_common.h.

#ifdef EFCOMPAT_CORE_BUILD
#define EFC_API __declspec(dllexport)
#else
#define EFC_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Returns efc::kAbiVersion. Callers must refuse to call into a DLL with a
// different ABI.
EFC_API int WINAPI EfcAbiVersion(void);

// Deploys (or re-validates) the classic explorerframe.dll payload:
// seeds from sourcePath, from the published Windhawk mod storage, or downloads
// it from the symbol server, verifies the SHA-256 and copies the MUN/MUI
// resources. rootOverride may be NULL, in which case the folder of
// efcompatcore.dll is used.
// Returns 0 on success, otherwise an efc::Result error code.
EFC_API int WINAPI EfcEnsurePayload(int allowDownload, const wchar_t* sourcePath,
                                    const wchar_t* rootOverride);

// Installs the hooks in the current process. Must run inside explorer.exe.
// force != 0 skips the explorer.exe host check (debugging only).
EFC_API int WINAPI EfcInitialize(int force);

// Removes the hooks, unpins the payload and closes the log.
EFC_API int WINAPI EfcUninitialize(void);

// 1 when the classic copy is deployed and pinned by this process.
EFC_API int WINAPI EfcPayloadReady(void);

// Verifies the deployed classic copy against the expected SHA-256.
// Returns 0 when it matches; the actual hash is copied into hexOut.
EFC_API int WINAPI EfcVerifyPayload(wchar_t* hexOut, int cchHexOut);

// Copies the last error message of this thread into buffer.
EFC_API int WINAPI EfcGetLastMessage(wchar_t* buffer, int cchBuffer);

// Fills buffer with a multi-line status report; returns the character count.
EFC_API int WINAPI EfcQueryStatus(wchar_t* buffer, int cchBuffer);

#ifdef __cplusplus
}
#endif
