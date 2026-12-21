# QTTabBar EFCompat — 独立 EXE 版 Classic Explorerframe 补丁

把 Windhawk mod `classic-explorerframe-mtoolfix` 的 hook 逻辑从 Windhawk 运行时里剥离出来，改成
「**部署 + 注入器 EXE** + **真正干活的 DLL**」两部分，并挂进 QTTabBar 自己的 WiX 安装流程。
目标与原来一致：在 Windows 11 24H2（build 26100）及以上把 `explorerframe.dll` 换回经典版本，
从而恢复文件夹窗口里的菜单栏、OpenShell 的 Classic Explorer 工具栏、Quero 工具栏、
Flexible Explorer Toolbars Deluxe 的搜索栏等；同时把 `MToolExtend.dll`、`FluentContextMenu.dll`
这类 consumer 对 `explorerframe.dll` 的读取重定向到经典副本，避免它们用 System32 版本的
IAT 偏移去访问经典副本而崩溃（`MToolExtend+0x70C06`、`FluentContextMenu+0x5931`）。

```
EFCompat/
  config.ini                     运行配置（FrameConsumers / 下载开关 / 日志级别）
  build.bat                      MSVC 一键构建（x64 Release）
  EFCompat.sln                   VS 解决方案
  efcompatcore/
    efcompatcore.vcxproj
    src/efc_common.h             公共声明（路径、配置、日志、payload）
    src/paths.cpp                存储路径、架构、版本判断
    src/config.cpp               config.ini 读写、FrameConsumers 解析
    src/log.cpp                  文件日志 + OutputDebugString
    src/payload.cpp              SHA-256、符号服务器下载、MUN/MUI 资源、文件钉住
    src/frame.cpp                MinHook：LoadLibraryExW + CreateFileW/A/2
    src/core.cpp                 DllMain、导出 ABI、初始化/卸载
    src/efc_frame.h
    src/efcompat_api.h           导出 ABI（EXE 通过 GetProcAddress 调用）
  efcompat/
    efcompat.vcxproj
    src/efcompat.h
    src/main.cpp                 命令行解析、UAC 自提权
    src/util.cpp                 路径/提权/提权运行/schtasks/日志
    src/install.cpp              install / uninstall、登录看门狗任务
    src/inject.cpp               CreateRemoteThread 注入、模块探测
    src/commands.cpp             inject / watch / status / restart / help
```

## 1. 两个角色的分工

**`efcompatcore.dll`（核心）**：原 mod 的全部运行期逻辑，只是把 Windhawk 的 API 换掉：

| 原实现 | 现在 |
| --- | --- |
| `Wh_GetModStoragePath` | DLL 自身所在目录（`<安装目录>\EFCompat`），见 `paths.cpp` |
| `Wh_SetFunctionHook` | 仓库自带的 `MinHook`（`frame.cpp`） |
| `Wh_Log` | `logs\efcompat-explorer-<pid>.log` + `OutputDebugString`（`log.cpp`） |
| `Wh_GetStringSetting` | `config.ini` 的 `[General] FrameConsumers`（`config.cpp`） |
| `Wh_ModInit` / `Wh_ModUninit` | 导出 `EfcInitialize` / `EfcUninitialize`，`DllMain` 里对 explorer.exe 自动初始化 |

保留的关键行为：

- 符号服务器下载经典 `explorerframe.dll`，**SHA-256 校验后才落盘**；校验失败直接删除，绝不使用未校验文件。
- 复用 Windhawk 版已下载的副本（`C:\ProgramData\Windhawk\Engine\ModsWritable\mod-storage\classic-explorerframe\x64\explorerframe.dll`），切换方案时不用重新下载。
- 复制 `SystemResources\explorerframe.dll.mun` 和 `System32\<lang>\explorerframe.dll.mui`：经典 DLL 没有资源，loader 按自身路径找 `..\SystemResources\*.mun` 和 `<lang>\*.mui`。安装阶段以 SYSTEM 身份运行，`GetThreadPreferredUILanguages` 拿到的是 SYSTEM 的语言，因此会遍历 `System32` 下所有带 `explorerframe.dll.mui` 的语言目录全部预拷，任何一个用户登录都能找到对应 MUI。
- 用句柄钉住经典副本（`FILE_SHARE_READ`），避免运行中被替换/删除。
- `LoadLibraryExW` 重定向：镜像加载时强制 `LOAD_LIBRARY_SEARCH_SYSTEM32`，不让经典副本从 payload 目录解析导入。
- `CreateFileW/A/2` 重定向：**只对 allow-list 模块**、只对解析到 `System32\explorerframe.dll` 的**纯读**打开生效，并带递归保护；每次重定向都记日志，非 allow-list 调用按 debug 级别节流记录。
- 系统 DLL 已被文件夹窗口占用（`CabinetWClass` 存在）时直接报 `kErrSystemDllInUse`，提示重启 Explorer，而不会留一个"半生效"状态。

**`efcompat.exe`（加载器）**：只做部署与注入，不做 hook。

```
efcompat.exe install  [/quiet] [/gui] [/no-download] [/restart] [/consumers:"A.dll;B.dll"] [/source:<file>]
efcompat.exe uninstall [/quiet]
efcompat.exe inject   [/quiet]
efcompat.exe watch    [/quiet] [/once] [/timeout:<秒>]
efcompat.exe status
efcompat.exe restart  [/quiet]
efcompat.exe gui [/startup]
```

Running `efcompat.exe` without arguments (or using `efcompat.exe gui`) opens the interactive control panel. Closing the window hides it in the notification area; use the tray icon to reopen it, toggle automatic injection for new Explorer processes, toggle Windows startup, or exit. The startup option is also available in the window. When launched at logon, EFCompat stays hidden in the notification area, installs/enables EFCompat once, then restarts Explorer; startup launches request administrator elevation as needed. The panel starts in a compact view with Install, Restart Explorer, startup/monitoring settings, and an execution log; use View → Show advanced options for the remaining actions and install settings. The interface defaults to the Windows UI language (English or Simplified Chinese) and can be switched from the Language menu. Actions show their output and success/failure status, and request administrator elevation when needed.

- `install`：检查 build ≥ 26100 → 写 `FrameConsumers`（仅在传了 `/consumers` 时）→ 调 `EfcEnsurePayload`
  （优先校验并使用随安装包发布的 `payload`，也可用本地 `/source`；只有未指定 `/no-download` 且配置允许时才联网下载）→ 根据 `MonitorNewExplorer` 设置注册登录看门狗任务并启动常驻看门狗（默认启用）→ 立即注入当前所有 `explorer.exe`。
- `/gui` 会弹出安装结果对话框，等待至多 10 秒后报告当前 Explorer 进程中已加载 EFCompat 的数量，并提示重启电脑；无 `/gui` 时继续使用命令行输出。
- 看门狗：`HKCU/HKLM` 无关，用 **`schtasks /SC ONLOGON /RU SYSTEM /RL HIGHEST`** 注册任务
  `QTTabBar EFCompat Watchdog`，命令为 `"<安装目录>\EFCompat\efcompat.exe" watch /quiet`。
  常驻后每 100ms 枚举 `explorer.exe`，一旦出现新进程就用 `CreateRemoteThread` + `LoadLibraryW` 注入；
  每个进程最多重试 3 次，已注入或重试耗尽的进程会缓存状态，不再反复扫描其完整模块列表，并在进程退出后清除缓存。单实例由命名互斥量保证。
  通知区菜单中的“监控并自动注入新 Explorer”选项会同时启用/停用当前看门狗与登录任务，并将状态写入 `config.ini` 的 `[General] MonitorNewExplorer`；安装时尊重此设置。
- 注入不依赖本机 kernel32 地址碰运气：先用 `GetModuleHandleExW(FROM_ADDRESS)` 找出 `LoadLibraryW`
  落在哪个模块（实际是 `kernelbase.dll`），再在目标进程的模块快照里取同名模块基址，按偏移算出
  目标进程内的函数地址，所以 ASLR/动态基址下也成立。32 位目标进程直接跳过（DLL 是 x64）。
- `restart` 不粗暴地"杀掉再让系统随便拉起"：先复制当前 explorer 的 token，再 `TerminateProcess`，
  优先等待 `AutoRestartShell` 自动重启；5 秒内没回来就用复制出来的 token `CreateProcessAsUser`
  （失败再退 `CreateProcessWithTokenW`），保证新 Explorer 仍在用户会话、非提权。
- `install` 还会给 `logs` 目录授予 `BUILTIN\Users` 修改权限（`icacls`，SID 形式，避免本地化组名问题）：目录和文件是 SYSTEM 装的，默认 ACL 下 explorer.exe（普通用户、中完整性）写不进自己的日志。
- `uninstall`：停看门狗（停止事件 + 记录 PID 兜底）、删任务、删 `payload` 与 `logs`；经典副本若仍被运行中的 Explorer 映射着，删不掉就登记 `MOVEFILE_DELAY_UNTIL_REBOOT` 下次开机清理；提示重启 Explorer 卸载进程内 hook。

## 2. 运行期目录布局

```
<QTTabBar 安装目录>\EFCompat\
  efcompat.exe
  efcompatcore.dll
  config.ini
  payload\
    SystemResources\explorerframe.dll.mun
    x64\explorerframe.dll            <- 随安装包发布的经典副本（SHA-256 校验后钉住）
    x64\<lang>\explorerframe.dll.mui
  logs\
    efcompat-explorer-<pid>.log      <- explorer 进程内日志
    efcompat-tool.log                <- EXE/看门狗日志
    watchdog.pid
```

## 3. 安装流程衔接（改动位置）

`Installer/Installer.wxs`：

1. 新增 `EFCompat` 子目录，安装加载器、配置和随包提供的 `payload` 文件；在安装界面提供默认勾选的 EFCompat 选项。启用时在 HKCR 注册 QTTabBar EFCompat 右键菜单入口（文件夹、文件夹背景和桌面背景），菜单项直接以 GUI 模式启动，并显示内嵌的文件夹/绿色勾选兼容图标。
2. `InstallExecuteSequence` 里在 `InstallFiles` 之后、`StartExplorer` 之前执行
   `"[INSTALLLOCATION]EFCompat\efcompat.exe" install /quiet /no-download`；安装完成后由退出界面以 GUI 模式显示实际注入状态。
   此时原有的 `KillExplorer` 已经把 Explorer 停掉，所以安装器启动看门狗后，
   `StartExplorer` 拉起的那个 Explorer 会被看门狗在进程刚出现时注入——**hook 赶在第一个文件夹窗口之前完成**，
   这正是 consumer 偏移匹配能成立的前提。
3. 卸载时在 `RemoveFiles` 之前执行 `... uninstall /quiet`，先停看门狗再删文件。
4. 自定义动作使用 `WixQuietExec`（`WixUtilExtension`），`Return="ignore"`：补丁失败只写日志，不让 QTTabBar 装不上。

`InstallerMini/Installer.wxs` 同样加了组件和动作；该安装器没有"先杀 Explorer"的动作，所以补丁在
下一次 Explorer 启动（看门狗）或用户手动 `restart` 后生效；并在 `InstallerMini.wixproj` 里补了 `WixUtilExtension`。

`Installer/Build-Installer.ps1` 在打包 MSI 前先构建两个 EFCompat 工程（x64 Release），并从 Microsoft 符号服务器下载经典 x64 `explorerframe.dll`，校验 SHA-256 后再打包。安装器只在目标文件不存在时部署该 DLL，不覆盖已有文件。MUI 文件不会从仓库静态打包；EFCompat 安装时会从目标 Windows 的 `SystemResources` 和 `System32` 复制 MUN/MUI 文件，以匹配目标系统实际安装的语言。

## 4. 构建

```
EFCompat\build.bat
```

需要 VS2022（v143）与 Windows 10/11 SDK。产物：

```
EFCompat\bin\Release\efcompat.exe
EFCompat\bin\Release\efcompatcore.dll
```

静态 CRT（`/MT`），所以不依赖 VC++ 运行库；MinHook 源码直接编进 DLL，不需要额外 DLL。

## 5. 已知限制与注意事项

- 仅 Windows 11 build 26100+；低于该版本 `install` 会以错误码退出（`EfcEnsurePayload` 返回 2）。
- QTTabBar 安装包使用随包发布的 `payload`，并关闭运行时下载；目标路径已有 `explorerframe.dll` 时安装器不会覆盖。手动运行时仍可通过 `/source:<经典 explorerframe.dll>` 或 `PayloadSource` 指定经过哈希校验的本地副本。
- 注入必须赶在第一个 `CabinetWClass` 窗口之前。已经在跑的 Explorer 若已有文件夹窗口，注入后会记
  `kErrSystemDllInUse` 并提示重启——这是有意为之，不做"半个进程"的补丁。
- 企业环境若启用 AppLocker/EDR 白名单，需要放行 `efcompat.exe`、`efcompatcore.dll`，并允许
  `CreateRemoteThread` 到 `explorer.exe`；正式分发建议给 EXE/DLL 做代码签名，否则 SmartScreen 与部分
  安全软件会拦注入行为。
- 卸载需要重启 Explorer（或重启系统）才能真正把 hook 从进程里拿掉。
- 与 Windhawk 原 mod 不要同时启用：两者都会重定向同一个 DLL，先卸载其中一个。
- `FrameConsumers` 是 allow-list，默认 `MToolExtend.dll;FluentContextMenu.dll;ExplorerBlurMica.dll`；
  遇到新的 consumer 崩溃，把它的模块名加进 `config.ini` 即可，无需重新编译。
