@echo off
rem Builds build\fullscreen_cost.exe. It does not run it: without --small it takes the whole screen.
rem It starts build\island.exe, so build.cmd goes first.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\fullscreen mkdir build\fullscreen
rc /nologo /fo build\fullscreen\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\fullscreen\ /Febuild\fullscreen_cost.exe test\fullscreen_cost.cpp /link build\fullscreen\island.res || exit /b 1
