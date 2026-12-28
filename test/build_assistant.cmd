@echo off
rem Builds build\assistant_test.exe (the assistant, with Claude and Windows made up) and runs it. Exit code 1 on any
rem failure. Nothing is clicked, no real key is read, nothing sent off this PC; the real screen is taken into memory once.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\assistant mkdir build\assistant
rc /nologo /fo build\assistant\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\assistant\ /Febuild\assistant_test.exe src\assistant.cpp src\hands.cpp src\post.cpp src\ring.cpp test\assistant_test.cpp /link build\assistant\island.res || exit /b 1
build\assistant_test.exe %*
