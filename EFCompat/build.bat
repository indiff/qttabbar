@echo off
setlocal EnableDelayedExpansion
rem Builds efcompatcore.dll (hook + payload) and efcompat.exe (deployer/injector)
rem for x64/Release into EFCompat\bin\Release.
rem Requires Visual Studio 2022 (v143 toolset) with the Windows 10/11 SDK.

set "ROOT=%~dp0"
set "MSBUILD="

rem 1. MSBuild already on PATH (Developer Command Prompt).
where msbuild >nul 2>nul && set "MSBUILD=msbuild"

rem 2. Ask vswhere for the newest installation that has the MSBuild component.
if not defined MSBUILD (
    set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
    if exist "!VSWHERE!" (
        for /f "usebackq tokens=*" %%i in (`"!VSWHERE!" -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set "MSBUILD=%%i"
    )
)

rem 3. Last resort: the default VS2022 install locations.
if not defined MSBUILD (
    for %%d in ("%ProgramFiles%" "%ProgramFiles(x86)%") do (
        for %%e in ("%%~d\Microsoft Visual Studio\2022\Community" "%%~d\Microsoft Visual Studio\2022\Professional" "%%~d\Microsoft Visual Studio\2022\Enterprise" "%%~d\Microsoft Visual Studio\2022\BuildTools") do (
            if exist "%%~e\MSBuild\Current\Bin\MSBuild.exe" if not defined MSBUILD set "MSBUILD=%%~e\MSBuild\Current\Bin\MSBuild.exe"
        )
    )
)

if not defined MSBUILD (
    echo MSBuild.exe not found. Install Visual Studio 2022 or run this from a Developer Command Prompt.
    exit /b 1
)

echo Using "%MSBUILD%"

"%MSBUILD%" "%ROOT%efcompatcore\efcompatcore.vcxproj" /p:Configuration=Release /p:Platform=x64 /nologo /v:minimal
if errorlevel 1 goto :failed

"%MSBUILD%" "%ROOT%efcompat\efcompat.vcxproj" /p:Configuration=Release /p:Platform=x64 /nologo /v:minimal
if errorlevel 1 goto :failed

echo.
echo Built:
echo   %ROOT%bin\Release\efcompatcore.dll
echo   %ROOT%bin\Release\efcompat.exe
exit /b 0

:failed
echo Build failed.
exit /b 1
