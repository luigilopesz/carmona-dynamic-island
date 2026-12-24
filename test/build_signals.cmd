@echo off
rem Builds build\signals_test.exe and runs it. Exit code 1 on any failure. The rules are fed made-up news; then the real
rem thing listens for 20 s. It only reads what Windows says: no microphone or camera is opened, nothing is shown.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\signals mkdir build\signals
rc /nologo /fo build\signals\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\signals\ /Febuild\signals_test.exe src\signals.cpp test\signals_test.cpp /link build\signals\island.res || exit /b 1
build\signals_test.exe
