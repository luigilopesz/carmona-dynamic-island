@echo off
rem Builds build\meetings_test.exe (the next meeting against a small server of its own on 127.0.0.1) and runs it. Exit
rem code 1 on any failure. Nothing goes to Google and nothing is opened; its folders are under build\meetings\.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\meetings mkdir build\meetings
rc /nologo /fo build\meetings\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\meetings\ /Febuild\meetings_test.exe src\meetings.cpp test\meetings_test.cpp /link build\meetings\island.res || exit /b 1
build\meetings_test.exe %*
