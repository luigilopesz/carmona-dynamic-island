@echo off
rem Builds build\claude_test.exe (the reader of the add-on's files) and runs it. Exit code 1 on any failure.
rem It writes its session files under build\claude\ and opens, focuses and moves nothing.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\claude mkdir build\claude
rc /nologo /fo build\claude\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\claude\ /Febuild\claude_test.exe src\claude.cpp test\claude_test.cpp /link build\claude\island.res || exit /b 1
build\claude_test.exe %*
