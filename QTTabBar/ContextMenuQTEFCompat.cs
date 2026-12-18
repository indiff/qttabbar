//    This file is part of QTTabBar, a shell extension for Microsoft
//    Windows Explorer.
//    Copyright (C) 2007-2021  Quizo, Paul Accisano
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

using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32;
using QTTabBarLib.Interop;
using SHDocVw;
using System.Windows.Forms;

namespace QTTabBarLib {
    [Guid("8AE1A0CE-4A02-48A5-99A6-D2D0A7C950F8"), ComVisible(true), ClassInterface(ClassInterfaceType.None)]
    public class ContextMenuQTEFCompat : IContextMenu, IShellExtInit {
        private const string KEYNAME = @"Directory\Background\shellex\ContextMenuHandlers\QTTabBar EFCompat";
        private const string EFCompatPath = @"C:\ProgramData\QTTabBar\EFCompat\efcompat.exe";
        private const uint CMD_OPEN_EFCOMPAT = 0;
        private const uint MF_STRING = 0x00000000;
        private const uint MF_BYPOSITION = 0x00000400;
        private const uint CMF_DEFAULTONLY = 0x00000001;

        [ComRegisterFunction]
        public static void Register(Type t) {
            string name = t.GUID.ToString("B");
            using(RegistryKey key = Registry.ClassesRoot.CreateSubKey(@"CLSID\" + name)) {
                key.SetValue(null, "QTTabBar EFCompat Context Menu");
            }
            using(RegistryKey key = Registry.ClassesRoot.CreateSubKey(KEYNAME)) {
                key.SetValue(null, name);
            }
        }

        [ComUnregisterFunction]
        public static void Unregister(Type t) {
            try {
                Registry.ClassesRoot.DeleteSubKeyTree(KEYNAME);
            }
            catch {
            }
        }

        public int QueryContextMenu(IntPtr hMenu, uint indexMenu, uint idCmdFirst, uint idCmdLast, uint uFlags) {
            if((uFlags & CMF_DEFAULTONLY) != 0) return 0;
            PInvoke.InsertMenu(hMenu, indexMenu, MF_BYPOSITION | MF_STRING,
                               (IntPtr)(idCmdFirst + CMD_OPEN_EFCOMPAT), "QTTabBar EFCompat");
            return 1;
        }

        public int InvokeCommand(ref CMINVOKECOMMANDINFO pici) {
            long verb = pici.lpVerb.ToInt64();
            if((verb >> 16) != 0) return unchecked((int)0x80070057); // E_INVALIDARG: string verbs unsupported.
            if((uint)verb != CMD_OPEN_EFCOMPAT) return unchecked((int)0x80070057);

            if(!File.Exists(EFCompatPath)) {
                bool chinese = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "zh";
                MessageBox.Show(
                    chinese
                        ? "未检测到 QTTabBar EFCompat，程序尚未安装。请先安装或修复 QTTabBar EFCompat。"
                        : "QTTabBar EFCompat is not installed. Please install or repair it first.",
                    "QTTabBar EFCompat",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Information);
                return 0;
            }

            try {
                Process.Start(new ProcessStartInfo {
                    FileName = EFCompatPath,
                    UseShellExecute = true,
                    WorkingDirectory = Path.GetDirectoryName(EFCompatPath)
                });
            }
            catch(Exception ex) {
                MessageBox.Show(
                    string.Format(CultureInfo.CurrentUICulture,
                        "Could not start QTTabBar EFCompat: {0}\r\n无法启动 QTTabBar EFCompat：{0}", ex.Message),
                    "QTTabBar EFCompat",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Error);
            }
            return 0;
        }

        public void GetCommandString(uint idCmd, uint uFlags, ref int pwReserved, IntPtr commandstring, uint cch) {
        }

        public void Initialize(IntPtr pidlFolder, IntPtr pDataObj, IntPtr hKeyProgID) {
        }
    }
}
