@echo off
rem Builds build\update_test.exe (updating, against a made-up GitHub on 127.0.0.1) and runs it. Exit code 1 on any
rem failure. Nothing goes to the real GitHub and Windows is not asked for an administrator; the programs it replaces are
rem small made-up ones and copies of its own, in a temp folder.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\update mkdir build\update
rc /nologo /fo build\update\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\update\ /Febuild\update_test.exe src\update.cpp src\post.cpp test\update_test.cpp /link build\update\island.res || exit /b 1
build\update_test.exe %*
