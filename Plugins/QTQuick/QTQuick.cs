//    This file is part of QTTabBar, a shell extension for Microsoft
//    Windows Explorer.
//    Copyright (C) 2010-2025  Quizo, Paul Accisano, indiff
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

using Microsoft.Win32;
using QTPlugin;
using QTPlugin.Interop;
using QTTabBarLib;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Media;
using System.Runtime.InteropServices;
using System.Text;
// using System.Management.Automation;
// using System.Management.Automation.Runspaces;
// using System.Management;
using System.Threading;
using System.Windows.Forms;

namespace Qwop {
    /// <summary>
    /// Plugin sample.
    /// 
    /// 	PluginAttribute
    ///			PluginType.Interactive      Indicates that the plugin has toolbar item and instantialized only when toolbar item is enabled.
    ///										It needs to inherit IBarButton or IBarCustomItem.
    ///										
    ///			PluginType.Background		Indicates that the plugin is instantialized even if toolbar item is not enabled.
    ///										This type plugin can have no toolbar item.
    ///		
    ///			Author, Name, Version, and Description are used in Options -> Plugins tab.
    /// </summary>
    [Plugin(PluginType.Interactive, Author = "indiff", Name = "QT Quick", Version = "1.0.0.1", Description = "Open QT options; restart Explorer with elevated privileges")]
    public class QTQuickButton : IBarDropButton
    {
        static readonly bool IsWin7 = Environment.OSVersion.Version >= new Version(6, 1);
        static readonly bool IsXP = Environment.OSVersion.Version.Major <= 5;

        private IPluginServer pluginServer;
        private IShellBrowser shellBrowser;

        private bool fFirstMenuDropDown = true;
        private string REG_ENV_PATH = @"SYSTEM\CurrentControlSet\Control\Session Manager\Environment";
        private List<Address> lstSelectedItems = new List<Address>();

        const int HWND_BROADCAST = 0xffff;
        const uint WM_SETTINGCHANGE = 0x001a;

        [DllImport("user32.dll", SetLastError = true, CharSet = CharSet.Auto)]
        static extern bool SendNotifyMessage(IntPtr hWnd, uint Msg, UIntPtr wParam, string lParam);


        public static void Uninstall() {
            // add codes here to delete saved settings, files, or registry keys if any.
            // see "Uninstallation" in Instructions.txt

           //  MessageBox.Show("uninstallation");
        }



        #region IPluginClient Members


        public void Open(IPluginServer pluginServer, IShellBrowser shellBrowser) {
            // called when this plugin class instantialized.

            this.pluginServer = pluginServer;
            this.shellBrowser = shellBrowser;


            // attached events are automatically detached when plugin closes.
            this.pluginServer.TabChanged += pluginServer_TabChanged;
            this.pluginServer.TabAdded += pluginServer_TabAdded;
            this.pluginServer.TabRemoved += pluginServer_TabRemoved;
            this.pluginServer.NavigationComplete += pluginServer_NavigationComplete;
            this.pluginServer.SettingsChanged += pluginServer_SettingsChanged;
            this.pluginServer.SelectionChanged += pluginServer_SelectionChanged;


      // Do not registering to the qttabbar menu.
         // registering to QTTabBar menu.
   //         this.pluginServer.RegisterMenu(this, MenuType.Both, "SampleSplitButton Menu test", true);

        }

        public void Close(EndCode code) {
            // If endCode is NOT EndCode.Hidden, QTTabBar loses the reference to this plugin instance after this call.
            // Clean up managed/unmanaged resources here if any.
            // 
            // EndCode.Hidden is passed only when this has PluginType.Background attribute and toolbar item is disabled by user.
            // In this case, the plugin is still alive and can interact with user. 
            // Do not clean up resources.
        }

        public bool QueryShortcutKeys(out string[] actions) {
            // to expose shortcut keys, 
            // set action names of key funcion.

            actions = new string[] { "Test MessageBox", "Test Beep" };
            return true;

            // or,

            //actions = null;
            //return false;
        }

        public void OnMenuItemClick(MenuType menuType, string menuText, ITab tab) {
            // user clicked registered menu.

            if(menuText == "SampleSplitButton Menu test") {
                if(menuType == MenuType.Tab) {
                    MessageBox.Show(tab.Address.Path);
                }
                else if(menuType == MenuType.Bar) {
                    pluginServer.ExecuteCommand(Commands.OpenTabBarOptionDialog, null);
                }
            }
        }

        public bool HasOption {
            get {
                return true;
            }
        }

        public void OnOption() {
            // plugin option button is pressed.

          //  MessageBox.Show("Option of SampleSplitButton");
        }

        public void OnShortcutKeyPressed(int iIndex) {
            // user pressed registered shortcut key.

            switch(iIndex) {
                case 0:
                    MessageBox.Show("Key shortcut pressed");
                    break;

                case 1:
                    SystemSounds.Beep.Play();
                    break;
            }
        }

        #endregion


        #region IBarButton Members

        public void InitializeItem() {
            // callled every time the interactive item is about to be added to the ToolBar.

            fFirstMenuDropDown = true;
        }

        public Image GetImage(bool fLarge) {
            // QTTabBar gets button image
            
            //   return fLarge ? Resource : Resource.SampleSplitButton_small;
            return fLarge ? Resource.Config_24 : Resource.Config_16;         
        }

        public void OnButtonClick() {
            // user clicked the plugin button.

            /*Address[] addresses;
            if(pluginServer.TryGetSelection(out addresses)) {
                int c = addresses.Length;

                string str = c + " items\r\n\r\n";
                for(int i = 0; i < c; i++) {
                    str += addresses[i].Path + "\r\n";
                }

                MessageBox.Show(str);

                lstSelectedItems.Clear();
                lstSelectedItems.AddRange(addresses);
            }*/

            QTTabBarClass.OpenOptionDialog();
        }

        public string Text {
            get {
                // text for button label, button tooltip, buttonbar option.

                return QTQuickLocalization.Get("Plugin.Text");
            }
        }

        public bool ShowTextLabel {
            get {
                return false;
            }
        }

        #endregion


        #region IBarDropButton Members

        public bool IsSplitButton {
            get {
                return true;
            }
        }


        private ToolStripDropDownMenu menu;

        public void OnDropDownOpening(ToolStripDropDownMenu menu) {
            // Called the dropdown menu is about to open.
            // No need to call "menu.SuspendLayout" or "menu.ResumeLayout".
            this.menu = menu;

            if(fFirstMenuDropDown) {
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.MyDocuments")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.System")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.Display")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.Network")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.SystemInfo")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.Explorer")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.Shutdown")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.SetPath")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.RemoveQTTabGroup")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.ExceptionLog")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.QTTabBarLog")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.SelectAll")));
                menu.Items.Add(new ToolStripMenuItem(QTQuickLocalization.Get("Menu.OpenEFCompat")));
                fFirstMenuDropDown = false;
            }
           
        }

        private  string filterEmpty( string ignoreFileName )
        {
            HashSet<string> hs = new HashSet<string>();
            string oldpath = Environment.GetEnvironmentVariable("PATH", EnvironmentVariableTarget.Machine);
            // Environment.GetEnvironmentVariable("PATH");
            string[] sArray = oldpath.Split(';');
            if (sArray.Length == 0)
            {
                return "";
            }
            foreach (string stmp in sArray)
            {

                if (!string.IsNullOrEmpty(stmp.Trim()) && !File.Exists(Path.Combine(stmp, ignoreFileName)))
                {
                    hs.Add(stmp);
                }
            }
            string[] strs = hs.ToArray();
            oldpath = String.Join(";", strs);
            return oldpath;
        }
      
        public void OnDropDownItemClick(ToolStripItem item, MouseButtons mouseButton) {
            // user clicked the dropdown menu item of this plugin button dropdown.

            if (mouseButton == MouseButtons.Left &&
                item.Text == QTQuickLocalization.Get("Menu.OpenEFCompat"))
            {
                string installDirectory = null;
                using (RegistryKey key = Registry.LocalMachine.OpenSubKey(@"Software\QTTabBar"))
                {
                    if (key != null)
                    {
                        installDirectory = key.GetValue("InstallLocation") as string;
                    }
                }

                if (String.IsNullOrWhiteSpace(installDirectory))
                {
                    string assemblyLocation = typeof(QTQuickButton).Assembly.Location;
                    if (!String.IsNullOrWhiteSpace(assemblyLocation))
                    {
                        try
                        {
                            string pluginDirectory = Path.GetDirectoryName(assemblyLocation);
                            DirectoryInfo pluginDirectoryInfo = new DirectoryInfo(pluginDirectory);
                            if (pluginDirectoryInfo.Parent != null)
                            {
                                installDirectory = pluginDirectoryInfo.Parent.FullName;
                            }
                        }
                        catch (ArgumentException ex)
                        {
                            MessageBox.Show(QTQuickLocalization.Get("Error.EFCompatStart") + ex.Message);
                            return;
                        }
                    }
                }

                if (String.IsNullOrWhiteSpace(installDirectory))
                {
                    MessageBox.Show(QTQuickLocalization.Get("Error.EFCompatMissing"));
                    return;
                }

                string efCompatPath = Path.Combine(installDirectory, "EFCompat", "efcompat.exe");
                if (!File.Exists(efCompatPath))
                {
                    MessageBox.Show(QTQuickLocalization.Get("Error.EFCompatMissing"));
                    return;
                }

                try
                {
                    Process.Start(new ProcessStartInfo
                    {
                        FileName = efCompatPath,
                       //  Arguments = "gui",
                        UseShellExecute = true
                    });
                }
                catch (System.ComponentModel.Win32Exception ex)
                {
                    MessageBox.Show(QTQuickLocalization.Get("Error.EFCompatStart") + ex.Message);
                }
                catch (InvalidOperationException ex)
                {
                    MessageBox.Show(QTQuickLocalization.Get("Error.EFCompatStart") + ex.Message);
                }
                return;
            }

            int idx = menu.Items.IndexOf(item);
            string path = null;
            if (mouseButton == MouseButtons.Left)
            {
                switch (idx)
                {
                    case 0: {
                            // 0. 我的文档
                            path = Environment.GetFolderPath(Environment.SpecialFolder.Personal);
                            break;
                    }
                    case 1 :{
                            // 1. 系统
                            if ( IsWin7 ) {
                                path = "::{26EE0668-A00A-44D7-9371-BEB064C98683}\\0\\::{BB06C0E4-D293-4F75-8A90-CB05B6477EEE}";
                                string spa_exe = Environment.GetEnvironmentVariable("systemroot") + "\\System32\\SystemPropertiesAdvanced.exe";
                                Process.Start(spa_exe);
                                return;
                            }
                            else if (IsXP) { }
                                //path = "::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\::{21EC2020-3AEA-1069-A2DD-08002B30309D}";
                            break;
                    }
                    case 2 :{
                            // 2. 显示
                            if ( IsWin7 )
                                path = "::{26EE0668-A00A-44D7-9371-BEB064C98683}\\0\\::{ED834ED6-4B5A-4BFE-8F11-A626DCB6A921}";
                            else if ( IsXP )
                                path = "::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\::{21EC2020-3AEA-1069-A2DD-08002B30309D}";
                            break;
                    }

                    case 3:
                        {
                            // 3. 网络连接
                            if (IsWin7)
                                path = "::{7007ACC7-3202-11D1-AAD2-00805FC1270E}";
                            else if (IsXP)
                                path = "::{7007ACC7-3202-11D1-AAD2-00805FC1270E}";
                            break;
                        }
                    case 444: {
                        string selectedPath = pluginServer.SelectedTab.Address.Path;
                        string binPath = Path.Combine(selectedPath, "bin");
                        string libPath = Path.Combine(selectedPath, "lib");
                        string toolsJar = Path.Combine(libPath, "tools.jar");
                        string dtJar = Path.Combine(libPath, "dt.jar");


                        if (String.IsNullOrEmpty(selectedPath) || !Directory.Exists(selectedPath))
                        {
                            MessageBox.Show(QTQuickLocalization.Get("Error.CurrentDirectoryMissing"));
                           // QTUtility.SoundPlay();
                            return;
                        }


                        if (String.IsNullOrEmpty(binPath) || !Directory.Exists(binPath))
                        {
                            MessageBox.Show(QTQuickLocalization.Get("Error.BinMissing"));
                           // QTUtility.SoundPlay();
                            return;
                        }



                        if (String.IsNullOrEmpty(libPath) || !Directory.Exists(libPath))
                        {
                            MessageBox.Show(QTQuickLocalization.Get("Error.LibMissing"));
                          //  QTUtility.SoundPlay();
                            return;
                        }

                        using (var envKey = Registry.LocalMachine.OpenSubKey(REG_ENV_PATH, true))
                        {
                            string oldPath = getOldPath(envKey);
                            envKey.SetValue("JAVA_HOME", selectedPath);
                            envKey.SetValue("PATH", joinDevPath(oldPath)  );
                            if (File.Exists(toolsJar) && File.Exists(dtJar))
                            {
                                envKey.SetValue("CLASSPATH", @".;%JAVA_HOME%\lib\tools.jar;%JAVA_HOME%\lib\dt.jar;" );
                            }
                            SendNotifyMessage((IntPtr)HWND_BROADCAST, WM_SETTINGCHANGE, (UIntPtr)0, "Environment");
                            MessageBox.Show(QTQuickLocalization.Get("Success.JavaHome"));
                        }
                        break;
                    }
                    case 44:
                        {
                            // 3. 设置当前目录JAVA_HOME
                            string selectedPath = pluginServer.SelectedTab.Address.Path;
                            string binPath = Path.Combine( selectedPath, "bin" );
                            string libPath = Path.Combine( selectedPath, "lib" );
                            string toolsJar = Path.Combine( libPath, "tools.jar" );
                            string dtJar = Path.Combine( libPath, "dt.jar" );


                            if(String.IsNullOrEmpty(selectedPath) || !Directory.Exists(selectedPath)) {
                                MessageBox.Show(QTQuickLocalization.Get("Error.CurrentDirectoryMissing"));
                               // QTUtility.SoundPlay();
                                return;
                            }

 
                            if(String.IsNullOrEmpty(binPath) || !Directory.Exists(binPath)) {
                                MessageBox.Show(QTQuickLocalization.Get("Error.BinMissing"));
                              //  QTUtility.SoundPlay();
                                return;
                            }


 
                            if(String.IsNullOrEmpty(libPath) || !Directory.Exists(libPath)) {
                                MessageBox.Show(QTQuickLocalization.Get("Error.LibMissing"));
                              //  QTUtility.SoundPlay();
                                return;
                            }

                            /*
 
                            if(String.IsNullOrEmpty(toolsJar) || !File.Exists(toolsJar)) {
                                MessageBox.Show(QTQuickLocalization.Get("Error.ToolsJarMissing"));
                                QTUtility.SoundPlay();
                                return;
                            }


 
                            if(String.IsNullOrEmpty(toolsJar) || !File.Exists(dtJar)) {
                                MessageBox.Show(QTQuickLocalization.Get("Error.DtJarMissing"));
                                QTUtility.SoundPlay();
                                return;
                            }
                            */


                          //  Environment.SetEnvironmentVariable("JAVA_HOME", selectedPath, EnvironmentVariableTarget.Machine);
                           // Environment.SetEnvironmentVariable("CLASSPATH", @".;%JAVA_HOME%\lib\tools.jar;%JAVA_HOME%\lib\dt.jar;", EnvironmentVariableTarget.Machine);
                            // 去重， 判断是否有 java home 删掉
                            string oldpath = filterEmpty( "java.exe" );


                          //  PowerShell.Create().AddCommand("setx")
                          //                     .AddParameter("JAVA_HOME", selectedPath)
                          //                     .AddParameter("/M")
                           //                    .Invoke();
                            Thread.Sleep( 800 );


                            if (File.Exists(toolsJar) && File.Exists(dtJar))
                            {
                               Environment.SetEnvironmentVariable("PATH", @"%JAVA_HOME%\bin;" + oldpath, EnvironmentVariableTarget.Machine);

                              //    PowerShell.Create().AddCommand("setx")
                              //                  .AddParameter("CLASSPATH", @".;%JAVA_HOME%\lib\tools.jar;%JAVA_HOME%\lib\dt.jar;")
                               //                 .AddParameter("/M")
                               //               .Invoke();
                                Thread.Sleep(800);
                            }



                           //   PowerShell.Create().AddCommand("setx")
                             //                    .AddParameter("PATH", @"%JAVA_HOME%\bin;" + oldpath)
                             //                    .AddParameter("/M")
                            //                    .Invoke();
                            Thread.Sleep(800);

                            MessageBox.Show(QTQuickLocalization.Get("Success.JavaHome"));
                            break;
                        }
                    case 55:
                        {
                            // 5. 设置当前目录M2_HOME
                            string selectedPath = pluginServer.SelectedTab.Address.Path;
                            string binPath = Path.Combine(selectedPath, "bin");
                            string mvnCmd = Path.Combine(binPath, "mvn.cmd");


                            if (String.IsNullOrEmpty(selectedPath) || !Directory.Exists(selectedPath))
                            {
                                MessageBox.Show(QTQuickLocalization.Get("Error.CurrentDirectoryMissing"));
                               // QTUtility.SoundPlay();
                                return;
                            }


                            if (String.IsNullOrEmpty(binPath) || !Directory.Exists(binPath))
                            {
                                MessageBox.Show(QTQuickLocalization.Get("Error.BinMissing"));
                             //   QTUtility.SoundPlay();
                                return;
                            }




                            if (String.IsNullOrEmpty(mvnCmd) || !File.Exists(mvnCmd))
                            {
                                MessageBox.Show(QTQuickLocalization.Get("Error.MvnMissing"));
                              //  QTUtility.SoundPlay();
                                return;
                            }

                           // Environment.SetEnvironmentVariable("M2_HOME", selectedPath, EnvironmentVariableTarget.Machine);
                            /*
                            PowerShell.Create().AddCommand("setx")
                                            .AddParameter("M2_HOME", selectedPath )
                                            .AddParameter("/M")
                                            .Invoke();
                            Thread.Sleep(800);

                            string oldpath = filterEmpty("mvn.cmd");
                          //  Environment.SetEnvironmentVariable("PATH", @"%M2_HOME%\bin;" + oldpath, EnvironmentVariableTarget.Machine);

                            PowerShell.Create().AddCommand("setx")
                                              .AddParameter("PATH", @"%M2_HOME%\bin;" + oldpath)
                                              .AddParameter("/M")
                                              .Invoke();
                            Thread.Sleep(800);
                            */

                            using (var envKey = Registry.LocalMachine.OpenSubKey(REG_ENV_PATH, true))
                            {
                                string oldPath = getOldPath(envKey);
                                envKey.SetValue("PATH", joinDevPath(oldPath));

                                envKey.SetValue("M2_HOME", selectedPath);

                                SendNotifyMessage((IntPtr)HWND_BROADCAST, WM_SETTINGCHANGE, (UIntPtr)0, "Environment");
                                MessageBox.Show(QTQuickLocalization.Get("Success.M2Home"));
                            }
                            break;
                        }
                    case 4:
                        {
                            // 4. 查看系统信息
                            string msinfo32 = Environment.GetEnvironmentVariable("systemroot") + "\\System32\\msinfo32.exe";
                            Process.Start(msinfo32);
                            break;
                        }
                    case 5:
                        {

                            try
                            {
                                if (!ExplorerRestarter.RestartExplorer())
                                {
                                    // 兜底：只在优雅+强杀都失败时提示，不要静默失败
                                    RestartExplorer();
                                }
                            }
                            catch (Exception ex)
                            {
                                MessageBox.Show("重启资源管理器出错：" + ex.Message);
                            }
                            break;
                        }
                    case 6:
                        {
                            // 6. 关机
                            IntPtr handle = GetShellTrayWnd();
                            CloseExplorer(handle, 1);
                            // PInvoke.PostMessage(hwndExplr, WM.CLOSE, IntPtr.Zero, (IntPtr)nCode)
                            Thread.Sleep(800);
                            break;
                        }
                    case 99:
                        {
                            // 9. 设置当前目录ANT_HOME
                            string selectedPath = pluginServer.SelectedTab.Address.Path;
                            string binPath = Path.Combine(selectedPath, "bin");
                            string antCmd = Path.Combine(binPath, "ant.cmd");

                            if (String.IsNullOrEmpty(selectedPath) || !Directory.Exists(selectedPath))
                            {
                                MessageBox.Show(QTQuickLocalization.Get("Error.CurrentDirectoryMissing"));
                               // QTUtility.SoundPlay();
                                return;
                            }


                            if (String.IsNullOrEmpty(binPath) || !Directory.Exists(binPath))
                            {
                                MessageBox.Show(QTQuickLocalization.Get("Error.BinMissing"));
                               // QTUtility.SoundPlay();
                                return;
                            }


                            if (String.IsNullOrEmpty(antCmd) || !File.Exists(antCmd))
                            {
                                MessageBox.Show(QTQuickLocalization.Get("Error.AntMissing"));
                              //  QTUtility.SoundPlay();
                                return;
                            }


                            using (var envKey = Registry.LocalMachine.OpenSubKey(REG_ENV_PATH, true))
                            {
                                string oldPath = getOldPath(envKey);
                                envKey.SetValue("ANT_HOME", selectedPath);
                                envKey.SetValue("PATH", joinDevPath(oldPath));
                                SendNotifyMessage((IntPtr)HWND_BROADCAST, WM_SETTINGCHANGE, (UIntPtr)0, "Environment");
                                MessageBox.Show(QTQuickLocalization.Get("Success.AntHome"));
                            }
                            break;
                        }
                    case 1010:
                        {
                            // 10. 设置当前目录MVND_HOME
                            string selectedPath = pluginServer.SelectedTab.Address.Path;
                            string binPath = Path.Combine(selectedPath, "bin");
                            string mvndexe = Path.Combine(binPath, "mvnd.exe");

                            if (String.IsNullOrEmpty(selectedPath) || !Directory.Exists(selectedPath))
                            {
                                MessageBox.Show(QTQuickLocalization.Get("Error.CurrentDirectoryMissing"));
                               // QTUtility.SoundPlay();
                                return;
                            }


                            if (String.IsNullOrEmpty(binPath) || !Directory.Exists(binPath))
                            {
                                MessageBox.Show(QTQuickLocalization.Get("Error.BinMissing"));
                             //   QTUtility.SoundPlay();
                                return;
                            }


                            if (String.IsNullOrEmpty(mvndexe) || !File.Exists(mvndexe))
                            {
                                MessageBox.Show(QTQuickLocalization.Get("Error.MvndMissing"));
                             //   QTUtility.SoundPlay();
                                return;
                            }


                            using (var envKey = Registry.LocalMachine.OpenSubKey(REG_ENV_PATH, true))
                            {
                                string oldPath = getOldPath(envKey);
                                envKey.SetValue("MVND_HOME", selectedPath);
                                envKey.SetValue("PATH", joinDevPath(oldPath));
                                SendNotifyMessage((IntPtr)HWND_BROADCAST, WM_SETTINGCHANGE, (UIntPtr)0, "Environment");
                                MessageBox.Show(QTQuickLocalization.Get("Success.MvndHome"));
                            }
                            break;
                        }


                    case 7:
                        {
                            // 11. 管理员方式启动
                            string selectedPath = pluginServer.SelectedTab.Address.Path;
                            string binPath = Path.Combine(selectedPath, "bin");
                            string mvndexe = Path.Combine(binPath, "mvnd.exe");
                            // string exePath = Path.Combine(Environment.ExpandEnvironmentVariables("%PROGRAMDATA%"), @"\QTTabBar\SetHome.exe");
                            //  string exePath = @"%PROGRAMDATA%\QTTabBar\SetHome.exe";

                            string exePath = @"C:\ProgramData\QTTabBar\SetHome.exe";
                            if (!File.Exists(exePath))
                            {
                                exePath = @"D:\ProgramData\QTTabBar\SetHome.exe";
                            }
                            if (!File.Exists(exePath))
                            {
                                exePath = @"E:\ProgramData\QTTabBar\SetHome.exe";
                            }
                            if (!File.Exists(exePath))
                            {
                                exePath = @"F:\ProgramData\QTTabBar\SetHome.exe";
                            }
                            if (!File.Exists(exePath))
                            {
                                exePath = @"G:\ProgramData\QTTabBar\SetHome.exe";
                            }
                            if (!File.Exists(exePath))
                            {
                                exePath = @"H:\ProgramData\QTTabBar\SetHome.exe";
                            }

                            if (File.Exists(exePath))
                            {
                                try
                                {
                                    var process = new Process
                                    {
                                        StartInfo =
                                        {
                                            WorkingDirectory = selectedPath,
                                            UseShellExecute = true,
                                            FileName = exePath,
                                            CreateNoWindow = true,
                                            Verb = "runas"
                                        }
                                    };
                                    process.Start();
                                }
                                catch (Exception e)
                                {
                                    QTUtility2.MakeErrorLog(e, "Setting Path");
                                }

                                /*new Thread(() =>
                                {
                                    Thread.Sleep( 3000 );

                                    
                                    PowerShell.Create().AddCommand("setx")
                                        .AddParameter("JAVA_HOME", selectedPath)
                                        .AddParameter("/M")
                                        .Invoke();
                                }).Start();*/
                            }
                            else {
                                MessageBox.Show(QTQuickLocalization.Get("Error.SetHomeMissing"));
                            }
                            break;
                        }

                    case 8:  // 删除group文件
                        {
                            string startUpFolderPath = Environment.GetFolderPath(Environment.SpecialFolder.Startup);
                            try
                            {
                                string[] groupFiles = Directory.GetFiles(startUpFolderPath, "*.QTTabGroup");
                                foreach (string groupFile in groupFiles) {
                                    File.Delete(groupFile);
                                }
                            }
                            catch (Exception e) {
                               // QTUtility2.MakeErrorLog(e);
                            }
                            break;
                        }

                    case 9:  // 删除 QTTabBarException.log
                    {
                        
                        string notepadExe = GuessNotepadPath();

                        string appdata = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
                        string appdataQT = Path.Combine(appdata, "QTTabBar");
                        if (!Directory.Exists(appdataQT))
                        {
                            Directory.CreateDirectory(appdataQT);
                        }
                        string logPath = Path.Combine(appdataQT, "QTTabBarException.log");

                        try
                        {
                            System.Diagnostics.Process process = new System.Diagnostics.Process();
                            process.StartInfo.WindowStyle = System.Diagnostics.ProcessWindowStyle.Normal;
                            process.StartInfo.FileName = notepadExe;
                            process.StartInfo.Arguments = " " + logPath;
                            process.StartInfo.WorkingDirectory = appdataQT;
                            process.Start();
                        }
                        catch (Exception e)
                        {
                            // QTUtility2.MakeErrorLog(e);
                        }
                        break;
                    }

                    case 10:  // QTTabBar.log
                        {
                            string notepadExe = GuessNotepadPath();
                            string appdata = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
                            string appdataQT = Path.Combine(appdata, "QTTabBar");
                            if (!Directory.Exists(appdataQT))
                            {
                                Directory.CreateDirectory(appdataQT);
                            }
                            string logPath = Path.Combine(appdataQT, "QTTabBar.log");

                            try
                            {
                                System.Diagnostics.Process process = new System.Diagnostics.Process();
                                process.StartInfo.WindowStyle = System.Diagnostics.ProcessWindowStyle.Normal;
                                process.StartInfo.FileName = notepadExe;
                                process.StartInfo.Arguments = " " + logPath;
                                process.StartInfo.WorkingDirectory = appdataQT;
                                process.Start();
                            }
                            catch (Exception e)
                            {
                                // QTUtility2.MakeErrorLog(e);
                            }
                            break;
                        }

                    case 11:
                        pluginServer.ExecuteCommand(Commands.SelectAll, null);
                        return;
                }
                
                // pluginServer.CreateTab(new Address(mydocument), -1, false, true);
                if (null != path)
                pluginServer.CreateTab(new Address(path), -1, false, false);

                
            }
            else if (mouseButton == MouseButtons.Right)
            {
                //QTUtility.AsteriskPlay();

                 // MessageBox.Show("Hello World");


                switch (idx)
                {
                    case 0:
                        {
                            // 0. 我的文档
                            path = Environment.GetFolderPath(Environment.SpecialFolder.Personal);
                            break;
                        }
                    case 1:
                        {
                            // 1. 系统
                            if (IsWin7)
                            {
                                path = "::{26EE0668-A00A-44D7-9371-BEB064C98683}\\0\\::{BB06C0E4-D293-4F75-8A90-CB05B6477EEE}";
                            }
                            else if (IsXP) { }
                            //path = "::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\::{21EC2020-3AEA-1069-A2DD-08002B30309D}";
                            break;
                        }
                    case 2:
                        {
                            // 2. 显示
                            if (IsWin7)
                                path = "::{26EE0668-A00A-44D7-9371-BEB064C98683}\\0\\::{ED834ED6-4B5A-4BFE-8F11-A626DCB6A921}";
                            else if (IsXP)
                                path = "::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\::{21EC2020-3AEA-1069-A2DD-08002B30309D}";
                            break;
                        }


                }

                if (null != path)
                    pluginServer.CreateTab(new Address(path), -1, false, false);
            }
           
          /*  if(item.Text == "Open folder") {
                if(mouseButton == MouseButtons.Left) {
                    string mydocument = Environment.GetFolderPath(Environment.SpecialFolder.Personal);
                    pluginServer.CreateTab(new Address(mydocument), -1, false, true);
                }
                else if(mouseButton == MouseButtons.Right) {
                    QTUtility.AsteriskPlay();
                }
            }
            else if(item.Text == "Test selection") {
                if(lstSelectedItems.Count > 0)
                    pluginServer.TrySetSelection(lstSelectedItems.ToArray(), false);
            }*/
        }

        private static void RestartExplorer()
        {
            // 5. 重启资源管理器
            /*
            foreach (Process p in Process.GetProcesses())
            {
                if (p.MainModule.ModuleName.Contains("explorer") == true)
                    p.Kill();
            }
            Process.Start("explorer.exe");
            */
            /*IntPtr handle = GetWin10ExplorerWnd();
            CloseExplorer(handle, 1);
            // PInvoke.PostMessage(hwndExplr, WM.CLOSE, IntPtr.Zero, (IntPtr)nCode)
            Thread.Sleep(800);
            Process.Start("explorer.exe");*/
            string MyDosComLine1, MyDosComLine2, MyDosComLine3;
            MyDosComLine1 = "taskkill /f /im explorer.exe";//返回根目录命令
            MyDosComLine2 = "start explorer.exe";//进入MyFiles目录
            Process myProcess = new Process();

            myProcess.StartInfo.FileName = "cmd.exe ";//打开DOS控制平台 
            myProcess.StartInfo.UseShellExecute = false;
            myProcess.StartInfo.CreateNoWindow = true;//是否显示DOS窗口，true代表隐藏;
            myProcess.StartInfo.RedirectStandardInput = true;
            myProcess.StartInfo.RedirectStandardOutput = true;
            myProcess.StartInfo.RedirectStandardError = true;
            myProcess.Start();
            StreamWriter sIn = myProcess.StandardInput;//标准输入流 
            sIn.AutoFlush = true;
            StreamReader sOut = myProcess.StandardOutput;//标准输入流

            StreamReader sErr = myProcess.StandardError;//标准错误流 
            sIn.Write(MyDosComLine1 + System.Environment.NewLine);//第一条DOS命令 
            sIn.Write(MyDosComLine2 + System.Environment.NewLine);//第二条DOS命令 
            sIn.Write("exit" + System.Environment.NewLine);//第四条DOS命令，退出DOS窗口
            string s = sOut.ReadToEnd();//读取执行DOS命令后输出信息 
            string er = sErr.ReadToEnd();//读取执行DOS命令后错误信息
            if (myProcess.HasExited == false)
            {
                myProcess.Kill();
            }
            else
            {
            }
            sIn.Close();
            sOut.Close();
            sErr.Close();
            myProcess.Close();
        }

        private string GuessNotepadPath()
        {
            var guessPath = @"Program Files\Notepad++\notepad++.exe";
            var pans = new[] { @"c:\", @"d:\", @"e:\", @"f:\", @"g:\", @"h:\" };
            foreach (var pan in pans)
            {
                var newGuessFilePath = pan + guessPath;
                if (File.Exists(newGuessFilePath))
                {
                    return newGuessFilePath;
                }
            }
            return "notepad.exe";
        }

        private static string joinDevPath(string oldPath)
        {
            return oldPath
                    + @"%JAVA_HOME%\bin;"
                    + @"%M2_HOME%\bin;"
                    + @"%MVND_HOME%\bin;"
                    + @"%ANT_HOME%\bin;";
        }

        private static string getOldPath(RegistryKey envKey)
        {
            object value = envKey.GetValue("PATH");
            string oldPath = value.ToString();
            oldPath = oldPath.Replace(@"%JAVA_HOME%\bin;", "");
            oldPath = oldPath.Replace(@"%M2_HOME%\bin;", "");
            oldPath = oldPath.Replace(@"%ANT_HOME%\bin;", "");
            oldPath = oldPath.Replace(@"%MVND_HOME%\bin;", "");
            

            oldPath = oldPath.Replace(@"%JAVA_HOME%\bin", "");
            oldPath = oldPath.Replace(@"%M2_HOME%\bin", "");
            oldPath = oldPath.Replace(@"%ANT_HOME%\bin", "");
            oldPath = oldPath.Replace(@"%MVND_HOME%\bin", "");
            

            if (!oldPath.EndsWith(";"))
            {
                oldPath = oldPath + ";";
            }
            return oldPath;
        }

        #endregion

    //    internal static readonly bool IsWin7 = Environment.OSVersion.Version >= new Version(6, 1);
        //   internal static readonly bool IsXP = Environment.OSVersion.Version.Major <= 5;

        #region  引入dll
        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        public static extern IntPtr FindWindowEx(IntPtr hwndParent, IntPtr hwndChildAfter, string lpszClass, string lpszWindow);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        public static extern bool PostMessage(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        public static extern IntPtr SendMessage(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
        public const Int32 CLOSE = 0x0010;
        #endregion

        // 关闭资源管理器，发送关闭消息
        public static void CloseExplorer(IntPtr hwndExplr, int nCode, bool doAsync = false)
        {
            if (IsXP && nCode == 0) nCode = 3;
            if (IsXP || doAsync)
            {
                PostMessage(hwndExplr, CLOSE, IntPtr.Zero, (IntPtr)nCode);
            }
            else
            {
                SendMessage(hwndExplr, CLOSE, IntPtr.Zero, (IntPtr)nCode);
            }
        }

        public static IntPtr GetShellTrayWnd()
        {
            return FindWindowEx(IntPtr.Zero, IntPtr.Zero, "Shell_TrayWnd", null);
        }

        public static IntPtr GetWin10ExplorerWnd()
        {
            return FindWindowEx(IntPtr.Zero, IntPtr.Zero, "CabinetWClass", null);
        }
        

        #region Event handlers

        private void pluginServer_SettingsChanged(object sender, PluginEventArgs e) {
        }

        private void pluginServer_NavigationComplete(object sender, PluginEventArgs e) {
        }

        private void pluginServer_TabChanged(object sender, PluginEventArgs e) {
        }

        private void pluginServer_TabAdded(object sender, PluginEventArgs e) {
        }

        private void pluginServer_TabRemoved(object sender, PluginEventArgs e) {
        }

        private void pluginServer_SelectionChanged(object sender, PluginEventArgs e) {
        }

        #endregion


        #region 新版重启资源管理器

        public static class ExplorerRestarter
        {
            // ---------------- 结构体 ----------------
            [StructLayout(LayoutKind.Sequential)]
            struct FILETIME { public uint lo; public uint hi; public ulong Value => ((ulong)hi << 32) | lo; }

            [StructLayout(LayoutKind.Sequential)]
            struct RM_UNIQUE_PROCESS { public int dwProcessId; public FILETIME ProcessStartTime; }

            [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
            struct RM_PROCESS_INFO
            {
                public RM_UNIQUE_PROCESS Process;
                [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string strAppName;
                [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)] public string strServiceShortName;
                public int ApplicationType;
                public uint AppStatus;
                public uint TSSessionId;
                [MarshalAs(UnmanagedType.Bool)] public bool bRestartable;
            }

            [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
            struct STARTUPINFO
            {
                public int cb;
                public string lpReserved, lpDesktop, lpTitle;
                public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
                public short wShowWindow, cbReserved2;
                public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
            }

            [StructLayout(LayoutKind.Sequential)]
            struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }

            // ---------------- Restart Manager ----------------
            [DllImport("rstrtmgr.dll", CharSet = CharSet.Unicode)]
            static extern int RmStartSession(out uint session, int flags, StringBuilder sessionKey);
            [DllImport("rstrtmgr.dll", CharSet = CharSet.Unicode)]
            static extern int RmRegisterResources(uint session, uint nFiles, string[] files,
                uint nApps, RM_UNIQUE_PROCESS[] apps, uint nServices, string[] services);
            [DllImport("rstrtmgr.dll", CharSet = CharSet.Unicode)]
            static extern int RmGetList(uint session, out uint nNeeded, ref uint nCount,
                [In, Out] RM_PROCESS_INFO[] infos, out uint rebootReasons);
            [DllImport("rstrtmgr.dll")]
            static extern int RmShutdown(uint session, int flags, IntPtr callback);
            [DllImport("rstrtmgr.dll")]
            static extern int RmRestart(uint session, int flags, IntPtr callback);
            [DllImport("rstrtmgr.dll")]
            static extern int RmEndSession(uint session);

            const int ERROR_MORE_DATA = 234;
            const int RmForceShutdown = 0x1;
            const int RmRebootReasonNone = 0;

            // ---------------- Win32 ----------------
            [DllImport("user32.dll", CharSet = CharSet.Unicode)]
            static extern IntPtr FindWindow(string cls, string win);
            [DllImport("user32.dll")]
            static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
            [DllImport("user32.dll")]
            static extern IntPtr GetShellWindow();
            [DllImport("user32.dll")]
            static extern int GetWindowThreadProcessId(IntPtr hWnd, out int pid);

            [DllImport("kernel32.dll", SetLastError = true)]
            static extern IntPtr OpenProcess(int access, bool inherit, int pid);
            [DllImport("kernel32.dll", SetLastError = true)]
            static extern bool GetProcessTimes(IntPtr h, out FILETIME creation, out FILETIME exit,
                out FILETIME kernel, out FILETIME user);
            [DllImport("kernel32.dll", SetLastError = true)]
            static extern bool CloseHandle(IntPtr h);
            [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
            static extern bool CreateProcessW(string app, string cmd, IntPtr pa, IntPtr ta, bool inherit,
                uint flags, IntPtr env, string cwd, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
            [DllImport("advapi32.dll", SetLastError = true)]
            static extern bool CreateProcessWithTokenW(IntPtr token, uint logonFlags, string app, string cmd,
                uint flags, IntPtr env, string cwd, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
            [DllImport("advapi32.dll", SetLastError = true)]
            static extern bool OpenProcessToken(IntPtr proc, uint access, out IntPtr token);
            [DllImport("advapi32.dll", SetLastError = true)]
            static extern bool DuplicateTokenEx(IntPtr existing, uint access, IntPtr attrs,
                int impersonationLevel, int tokenType, out IntPtr dup);

            const int PROCESS_QUERY_INFORMATION = 0x0400;
            const int TOKEN_QUERY = 0x0008, TOKEN_DUPLICATE = 0x0002, TOKEN_ASSIGN_PRIMARY = 0x0001;
            const uint MAXIMUM_ALLOWED = 0x02000000;
            const uint LOGON_WITH_PROFILE = 0x1;
            const uint CREATE_UNICODE_ENVIRONMENT = 0x00000400;


            // ① 定位主 shell：直接取 Shell_TrayWnd 的 pid，再补 ProcessStartTime
            static bool TryGetExplorer(out RM_UNIQUE_PROCESS result)
            {
                result = new RM_UNIQUE_PROCESS();
                IntPtr tray = FindWindow("Shell_TrayWnd", null);
                if (tray == IntPtr.Zero) return false;

                int pid; GetWindowThreadProcessId(tray, out pid);
                IntPtr h = OpenProcess(PROCESS_QUERY_INFORMATION, false, pid);
                if (h == IntPtr.Zero) return false;
                try
                {
                    FILETIME c, e, k, u;
                    if (!GetProcessTimes(h, out c, out e, out k, out u)) return false;
                    result.dwProcessId = pid;
                    result.ProcessStartTime = c;          // 必须是精确的创建时间，否则 Rm 注册失败
                    return true;
                }
                finally { CloseHandle(h); }
            }

            // ② 优雅退出（ExplorerPatcher 的 ExitExplorer）
            static bool ExitExplorerGracefully()
            {
                IntPtr tray = FindWindow("Shell_TrayWnd", null);
                return tray != IntPtr.Zero && PostMessage(tray, 0x5B4, IntPtr.Zero, IntPtr.Zero);
            }

            // ③ Restart Manager 版本（Begin + Finish 合一）
            static bool RestartByRestartManager(int waitMs = 3000)
            {
                RM_UNIQUE_PROCESS app;
                if (!TryGetExplorer(out app)) return false;

                uint session = 0;
                var key = new StringBuilder(33);           // CCH_RM_SESSION_KEY + 1
                if (RmStartSession(out session, 0, key) != 0) return false;
                try
                {
                    if (RmRegisterResources(session, 0, null, 1, new[] { app }, 0, null) != 0) return false;

                    uint needed = 0, count = 0, reason = 0;
                    int rc = RmGetList(session, out needed, ref count, null, out reason);
                    if (rc == ERROR_MORE_DATA)
                    {
                        count = needed;
                        var infos = new RM_PROCESS_INFO[count];
                        rc = RmGetList(session, out needed, ref count, infos, out reason);
                    }
                    if (rc != 0 || reason != RmRebootReasonNone) return false;   // 需要重启才能完成对话则放弃

                    RmShutdown(session, RmForceShutdown, IntPtr.Zero);
                    Thread.Sleep(waitMs);                                       // 等 shell 真正退干净
                    RmRestart(session, 0, IntPtr.Zero);                         // 由 RM 按原上下文拉起
                    return true;
                }
                finally { RmEndSession(session); }
            }



            static IntPtr GetShellUserToken()
            {
                // 先试 shell 窗口的令牌（不需要 SeTcbPrivilege，最稳）
                IntPtr shell = GetShellWindow();
                if (shell != IntPtr.Zero)
                {
                    int pid; GetWindowThreadProcessId(shell, out pid);
                    IntPtr proc = OpenProcess(PROCESS_QUERY_INFORMATION, false, pid);
                    if (proc != IntPtr.Zero)
                    {
                        try
                        {
                            IntPtr t;
                            if (OpenProcessToken(proc, TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY, out t))
                            {
                                IntPtr dup;
                                bool ok = DuplicateTokenEx(t, MAXIMUM_ALLOWED, IntPtr.Zero,
                                                           2 /*SecurityImpersonation*/, 1 /*TokenPrimary*/, out dup);
                                CloseHandle(t);
                                if (ok) return dup;
                            }
                        }
                        finally { CloseHandle(proc); }
                    }
                    return IntPtr.Zero;
                }
                return IntPtr.Zero;   // shell 已经被杀时返回 0，见下面的兜底
            }

            static bool StartExplorer(bool waitForTray = true)
            {
                string exe = System.IO.Path.Combine(
                    Environment.GetEnvironmentVariable("windir"), "explorer.exe");   // 绝不用相对路径

                IntPtr userToken = GetShellUserToken();
                var si = new STARTUPINFO { cb = Marshal.SizeOf(typeof(STARTUPINFO)) };
                PROCESS_INFORMATION pi = new PROCESS_INFORMATION();
                bool ok;

                if (userToken != IntPtr.Zero)          // 自己是提权进程 → 用登录用户令牌
                {
                    ok = CreateProcessWithTokenW(userToken, LOGON_WITH_PROFILE, exe, null,
                        0, IntPtr.Zero, null, ref si, out pi);
                    CloseHandle(userToken);
                }
                else                                   // 未提权 → 普通 CreateProcess 足够
                {
                    ok = CreateProcessW(exe, null, IntPtr.Zero, IntPtr.Zero, false,
                        CREATE_UNICODE_ENVIRONMENT, IntPtr.Zero, null, ref si, out pi);
                }

                if (!ok) return false;
                CloseHandle(pi.hThread); CloseHandle(pi.hProcess);

                if (waitForTray)
                {
                    for (int i = 0; i < 40; i++)                     // 最多 10 秒
                    {
                        if (FindWindow("Shell_TrayWnd", null) != IntPtr.Zero) return true;
                        Thread.Sleep(250);
                    }
                    return false;
                }
                return true;
            }


            public static bool RestartExplorer()
            {
                // 先拿令牌：explorer 一死，GetShellWindow() 就返回 0，令牌必须在杀之前取
                IntPtr userToken = GetShellUserToken();

                bool graceful = ExitExplorerGracefully();

                // 等旧进程消失（最多 5 秒），不行才兜底强杀
                for (int i = 0; i < 20 && Process.GetProcessesByName("explorer").Length > 0; i++)
                    Thread.Sleep(250);

                foreach (var p in Process.GetProcessesByName("explorer"))
                {
                    try { p.Kill(); p.WaitForExit(2000); } catch { }
                    break;  // 只处理一个主 shell，别把同名的其它进程也灭了
                }

                return StartExplorer();
            }


        }
        #endregion

    }
}