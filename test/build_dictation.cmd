@echo off
rem Builds build\dictation_test.exe (dictation, with everything around it made up) and runs it. Exit code 1 on any
rem failure. No key is pressed, no microphone started, nothing sent off this PC, and its clipboard is one of its own.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\dictation mkdir build\dictation
rc /nologo /fo build\dictation\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\dictation\ /Febuild\dictation_test.exe src\dictation.cpp src\post.cpp src\keys.cpp test\dictation_test.cpp /link build\dictation\island.res || exit /b 1
build\dictation_test.exe %*
