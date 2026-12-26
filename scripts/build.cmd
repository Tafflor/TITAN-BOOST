@echo off
rem Sechs Jobs, damit der Arbeitsspeicher auch auf kleineren PCs reicht.
rem Aufruf: scripts\build.cmd [CMake-Ziel]
setlocal
call "%~dp0env.cmd" || exit /b 1
cd /d "%~dp0.."
if not exist build\release\build.ninja cmake --preset release -DCMAKE_PREFIX_PATH="%QT_DIR%" || exit /b 1
if "%~1"=="" (cmake --build --preset release --parallel 6) else (cmake --build --preset release --parallel 6 --target %*)
