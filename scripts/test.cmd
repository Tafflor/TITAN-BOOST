@echo off
rem Fuehrt alle Tests aus. Dauer rund eine Minute.
setlocal
call "%~dp0env.cmd" || exit /b 1
cd /d "%~dp0.."
ctest --preset release %*
