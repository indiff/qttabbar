using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using Microsoft.Win32;
using System.Runtime.InteropServices;
using System.Text;

namespace QTTabBarLib {
    internal static class EverythingSearch {
        private const uint RequestFullPathAndFileName = 0x00000004;
        private const uint MaximumResults = 100;
        private const uint IpcError = 2;
        private const int ErrorLibraryNotFound = 126;
        private static readonly object SyncRoot = new object();
        private static bool libraryLoaded;

        internal static bool IsConnected {
            get {
                lock(SyncRoot) {
                    string error;
                    if(!EnsureLibraryLoaded(out error)) {
                        return false;
                    }

                    try {
                        return IsDatabaseLoaded();
                    }
                    catch(DllNotFoundException) {
                        return false;
                    }
                    catch(EntryPointNotFoundException) {
                        return false;
                    }
                    catch(BadImageFormatException) {
                        return false;
                    }
                }
            }
        }

        internal static bool TryQuery(string searchText, out List<string> paths, out string error) {
            paths = new List<string>();
            error = null;
            if(string.IsNullOrWhiteSpace(searchText)) {
                return true;
            }

            lock(SyncRoot) {
                if(!EnsureLibraryLoaded(out error)) {
                    return false;
                }

                try {
                    if(!IsDatabaseLoaded()) {
                        error = "The Everything database is not loaded.";
                        return false;
                    }

                    SetSearch(searchText);
                    SetRequestFlags(RequestFullPathAndFileName);
                    SetMax(MaximumResults);
                    SetOffset(0);
                    if(!Query(true)) {
                        uint lastError = GetLastError();
                        error = lastError == IpcError
                            ? "Everything is not running or its IPC is unavailable."
                            : "The Everything SDK query failed (error " + lastError + ").";
                        return false;
                    }

                    uint resultCount = Math.Min(GetNumResults(), MaximumResults);
                    for(uint index = 0; index < resultCount; index++) {
                        StringBuilder path = new StringBuilder(32768);
                        GetResultFullPathName(index, path, (uint)path.Capacity);
                        if(path.Length > 0) {
                            paths.Add(path.ToString());
                        }
                    }
                    return true;
                }
                catch(DllNotFoundException ex) {
                    error = "Could not load the Everything SDK: " + ex.Message;
                }
                catch(EntryPointNotFoundException ex) {
                    error = "The installed Everything SDK is incompatible: " + ex.Message;
                }
                catch(BadImageFormatException ex) {
                    error = "The Everything SDK does not match the Explorer process architecture: " + ex.Message;
                }
                return false;
            }
        }

        private static bool EnsureLibraryLoaded(out string error) {
            error = null;
            if(libraryLoaded) {
                return true;
            }

            string libraryName = Environment.Is64BitProcess ? "Everything64.dll" : "Everything32.dll";
            string installDirectory = null;
            using(RegistryKey key = Registry.LocalMachine.OpenSubKey(@"Software\QTTabBar")) {
                if(key != null) {
                    installDirectory = key.GetValue("InstallLocation") as string;
                }
            }

            string libraryPath = string.IsNullOrEmpty(installDirectory)
                ? null
                : Path.Combine(installDirectory, libraryName);
            if(string.IsNullOrEmpty(libraryPath) || !File.Exists(libraryPath)) {
                string assemblyDirectory = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
                string buildOutputPath = string.IsNullOrEmpty(assemblyDirectory)
                    ? null
                    : Path.Combine(assemblyDirectory, libraryName);
                if(!string.IsNullOrEmpty(buildOutputPath) && File.Exists(buildOutputPath)) {
                    libraryPath = buildOutputPath;
                }
            }
            if(string.IsNullOrEmpty(libraryPath) || !File.Exists(libraryPath)) {
                error = "The Everything SDK library is missing from the QTTabBar install directory.";
                return false;
            }

            if(LoadLibrary(libraryPath) == IntPtr.Zero) {
                int lastError = Marshal.GetLastWin32Error();
                error = lastError == ErrorLibraryNotFound
                    ? "Could not load the Everything SDK library: " + libraryPath
                    : "Could not load the Everything SDK library (Windows error " + lastError + "): " + libraryPath;
                return false;
            }

            libraryLoaded = true;
            return true;
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true, EntryPoint = "LoadLibraryW", ExactSpelling = true)]
        private static extern IntPtr LoadLibrary(string fileName);

        [DllImport("Everything32.dll", EntryPoint = "Everything_IsDBLoaded")]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool IsDatabaseLoaded32();

        [DllImport("Everything64.dll", EntryPoint = "Everything_IsDBLoaded")]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool IsDatabaseLoaded64();

        [DllImport("Everything32.dll", EntryPoint = "Everything_SetSearchW", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern void SetSearch32(string searchText);

        [DllImport("Everything64.dll", EntryPoint = "Everything_SetSearchW", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern void SetSearch64(string searchText);

        [DllImport("Everything32.dll", EntryPoint = "Everything_SetRequestFlags")]
        private static extern void SetRequestFlags32(uint requestFlags);

        [DllImport("Everything64.dll", EntryPoint = "Everything_SetRequestFlags")]
        private static extern void SetRequestFlags64(uint requestFlags);

        [DllImport("Everything32.dll", EntryPoint = "Everything_SetMax")]
        private static extern void SetMax32(uint maximumResults);

        [DllImport("Everything64.dll", EntryPoint = "Everything_SetMax")]
        private static extern void SetMax64(uint maximumResults);

        [DllImport("Everything32.dll", EntryPoint = "Everything_SetOffset")]
        private static extern void SetOffset32(uint offset);

        [DllImport("Everything64.dll", EntryPoint = "Everything_SetOffset")]
        private static extern void SetOffset64(uint offset);

        [DllImport("Everything32.dll", EntryPoint = "Everything_QueryW")]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool Query32([MarshalAs(UnmanagedType.Bool)] bool waitForResults);

        [DllImport("Everything64.dll", EntryPoint = "Everything_QueryW")]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool Query64([MarshalAs(UnmanagedType.Bool)] bool waitForResults);

        [DllImport("Everything32.dll", EntryPoint = "Everything_GetLastError")]
        private static extern uint GetLastError32();

        [DllImport("Everything64.dll", EntryPoint = "Everything_GetLastError")]
        private static extern uint GetLastError64();

        [DllImport("Everything32.dll", EntryPoint = "Everything_GetNumResults")]
        private static extern uint GetNumResults32();

        [DllImport("Everything64.dll", EntryPoint = "Everything_GetNumResults")]
        private static extern uint GetNumResults64();

        [DllImport("Everything32.dll", EntryPoint = "Everything_GetResultFullPathNameW", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern uint GetResultFullPathName32(uint index, StringBuilder path, uint pathSize);

        [DllImport("Everything64.dll", EntryPoint = "Everything_GetResultFullPathNameW", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern uint GetResultFullPathName64(uint index, StringBuilder path, uint pathSize);

        private static bool IsDatabaseLoaded() {
            return Environment.Is64BitProcess ? IsDatabaseLoaded64() : IsDatabaseLoaded32();
        }

        private static void SetSearch(string searchText) {
            if(Environment.Is64BitProcess) SetSearch64(searchText);
            else SetSearch32(searchText);
        }

        private static void SetRequestFlags(uint requestFlags) {
            if(Environment.Is64BitProcess) SetRequestFlags64(requestFlags);
            else SetRequestFlags32(requestFlags);
        }

        private static void SetMax(uint maximumResults) {
            if(Environment.Is64BitProcess) SetMax64(maximumResults);
            else SetMax32(maximumResults);
        }

        private static void SetOffset(uint offset) {
            if(Environment.Is64BitProcess) SetOffset64(offset);
            else SetOffset32(offset);
        }

        private static bool Query(bool waitForResults) {
            return Environment.Is64BitProcess ? Query64(waitForResults) : Query32(waitForResults);
        }

        private static uint GetLastError() {
            return Environment.Is64BitProcess ? GetLastError64() : GetLastError32();
        }

        private static uint GetNumResults() {
            return Environment.Is64BitProcess ? GetNumResults64() : GetNumResults32();
        }

        private static uint GetResultFullPathName(uint index, StringBuilder path, uint pathSize) {
            return Environment.Is64BitProcess
                ? GetResultFullPathName64(index, path, pathSize)
                : GetResultFullPathName32(index, path, pathSize);
        }
    }
}
