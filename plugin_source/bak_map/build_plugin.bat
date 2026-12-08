@echo off
rem Build bakMap as a KCSE plugin (loaded by KCSE's dinput8 proxy at game start).
rem No CMake/vcpkg: the plugin self-resolves engine offsets, so only the KCSE
rem header (header-only) plus our own core are needed.
setlocal EnableDelayedExpansion
call "C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d %~dp0
if not exist out mkdir out
if not exist out\plugin mkdir out\plugin

rem `build_plugin.bat public` -> runtime-only build in out\public (no editor UI, no hotkey,
rem no dev commands). The dev build in out\ stays exactly as it was.
set MODE=%1
set OUTDIR=out
set DEFS=
if /I "%MODE%"=="public" (
  set OUTDIR=out\public
  set DEFS=/DBAK_RUNTIME_ONLY=1
  rem build stamp = SHA-1 of the files in public_source_files.txt (see plugin_stamp.py), embedded in the DLL
  set STAMP=
  for /f "delims=" %%i in ('py -3.11 "%~dp0plugin_stamp.py"') do set STAMP=%%i
  rem without Python the DLL still builds, just unstamped (a packager then refuses it)
  if not "!STAMP!"=="" set DEFS=!DEFS! /DBAK_PUBLIC_BUILD_STAMP=\"!STAMP!\"
)
if not exist %OUTDIR% mkdir %OUTDIR%
if not exist %OUTDIR%\plugin mkdir %OUTDIR%\plugin

set IMG=third_party\imgui

cl /nologo /std:c++17 /O2 /W3 /EHsc /D_CRT_SECURE_NO_WARNINGS %DEFS% ^
   /I "%~dp0." /I "%~dp0..\libKCD2\include" ^
   /Fo%OUTDIR%\plugin\ ^
   /LD kcse_plugin.cpp bak_log.cpp palette.c browser.c browser_usable.c palette_npc.c statusbar.c img.cpp bak_map.c bak_addrlib.c ^
   /link /OUT:%OUTDIR%\bak_map_kcse.dll user32.lib gdi32.lib comctl32.lib uxtheme.lib gdiplus.lib
if errorlevel 1 (
  echo BAK_PLUGIN_FAILED
  exit /b 1
)
echo BAK_PLUGIN_OK
dir %OUTDIR%\bak_map_kcse.dll | findstr bak_map_kcse