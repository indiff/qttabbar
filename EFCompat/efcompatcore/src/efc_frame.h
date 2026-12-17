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

#include "efc_common.h"

namespace efc {

// Installs the in-process hooks:
//   kernelbase!LoadLibraryExW  - redirects loads of explorerframe.dll to the
//                                pinned classic copy;
//   kernelbase!CreateFileW/A/2 - redirects reads made by the allow-listed
//                                modules (config FrameConsumers) so those
//                                components compute IAT offsets against the
//                                classic copy instead of System32.
bool InstallFrameRedirect(const Config& config);
void UninstallFrameRedirect();

// True when folder windows already run on System32\explorerframe.dll, in which
// case an in-process hook cannot change anything any more.
bool IsSystemExplorerFrameInUse();

} // namespace efc
