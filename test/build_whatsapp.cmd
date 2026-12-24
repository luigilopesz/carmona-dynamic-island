@echo off
rem Builds build\whatsapp_test.exe and runs it. Exit code 1 on any failure. It makes silent notifications of its own,
rem under Windows PowerShell's name, and removes them: nothing is shown, opened or brought to the front.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\whatsapp mkdir build\whatsapp
rc /nologo /fo build\whatsapp\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\whatsapp\ /Febuild\whatsapp_test.exe src\whatsapp.cpp test\whatsapp_test.cpp /link build\whatsapp\island.res || exit /b 1
build\whatsapp_test.exe %*
