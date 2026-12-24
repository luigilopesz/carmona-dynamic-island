@echo off
rem Builds build\asks\asks_test.exe (Claude's questions, their pipe and the click's origin) and runs it. Exit code 1 on any failure.
rem Its pipe has a name of its own, so an island that runs is left out of it. Nothing is shown. With the argument
rem "build" it is only built: test\addon\island_test.js uses it as its island.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\asks mkdir build\asks
rc /nologo /fo build\asks\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /DISLAND_TEST /Fobuild\asks\ /Febuild\asks\asks_test.exe src\asks.cpp src\shape.cpp src\window.cpp test\asks_test.cpp /link build\asks\island.res || exit /b 1
if "%~1"=="build" exit /b 0
build\asks\asks_test.exe
