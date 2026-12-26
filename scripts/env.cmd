@echo off
rem Richtet MSVC x64 sowie CMake und Ninja aus Visual Studio 2022 ein.
if defined VSCMD_VER goto :eof
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -version [17^,18^) -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT echo Visual Studio 2022 mit C++ wurde nicht gefunden.& exit /b 1
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
set "PATH=%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
if not defined QT_DIR set "QT_DIR=C:\Qt\6.8.3\msvc2022_64"
set "PATH=%QT_DIR%\bin;%PATH%"
