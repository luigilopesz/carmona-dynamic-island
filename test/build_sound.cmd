@echo off
rem Builds build\sound_test.exe (the wave's hearing, with the logic for its smoothing) and runs it. Exit code 1 on any
rem failure. Arguments are passed on.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\sound mkdir build\sound
rc /nologo /fo build\sound\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\sound\ /Febuild\sound_test.exe src\sound.cpp src\logic.cpp test\sound_test.cpp /link build\sound\island.res || exit /b 1
build\sound_test.exe %*
