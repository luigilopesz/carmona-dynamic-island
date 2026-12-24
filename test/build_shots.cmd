@echo off
rem Builds build\shots_test.exe (screenshots, in a folder of its own under build\shots\) and runs it. Exit code 1 on any
rem failure. Nothing is opened or dragged.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\shots mkdir build\shots
rc /nologo /fo build\shots\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\shots\ /Febuild\shots_test.exe src\shots.cpp test\shots_test.cpp /link build\shots\island.res || exit /b 1
build\shots_test.exe %*
