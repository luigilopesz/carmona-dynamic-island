@echo off
rem Builds and runs the logic tests. Exit code 1 on any failure.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\logic mkdir build\logic
rc /nologo /fo build\logic\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Isrc /Fobuild\logic\ /Febuild\logic_test.exe src\logic.cpp src\shape.cpp test\logic_test.cpp /link build\logic\island.res || exit /b 1
build\logic_test.exe
