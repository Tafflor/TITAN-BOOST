@echo off
rem Baut Release, Programmverzeichnis dist und Setup. Ergebnis: build\installer
rem Mit keys\update.key entsteht zusaetzlich build\update: diese drei Dateien ins GitHub-Release laden.
setlocal
call "%~dp0env.cmd" || exit /b 1
call "%~dp0build.cmd" || exit /b 1
cd /d "%~dp0.."
cmake --install build\release --prefix dist || exit /b 1
if not defined ISCC set "ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
if not exist "%ISCC%" set "ISCC=%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe"
if not exist "%ISCC%" echo Inno Setup 6 wurde nicht gefunden. ISCC auf den Pfad zu ISCC.exe setzen.& exit /b 1
"%ISCC%" /Qp installer\TitanBoost.iss || exit /b 1
if not exist keys\update.key echo Ohne keys\update.key wird kein Update signiert.& exit /b 0
if exist build\update rmdir /s /q build\update
set "PATH=%QT_DIR%\bin;%PATH%"
for /f "delims=" %%v in ('powershell -NoProfile -Command "(Get-Item dist\TitanBoost.exe).VersionInfo.ProductVersion"') do set "VER=%%v"
build\release\bin\titan_release.exe sign keys\update.key "build\installer\TitanBoost-%VER%-Setup.exe" %VER% resources\changelog.txt resources\changelog_en.txt build\update || exit /b 1
