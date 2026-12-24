@echo off
rem Builds build\pointer_test.exe (the big pointer) and runs it: nothing on the screen. Exit code 1 on any failure.
rem build\pointer_test.exe --screen, run by hand, is the part that shows itself: about 25 s on screen.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\pointer mkdir build\pointer
rc /nologo /fo build\pointer\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Isrc /Fobuild\pointer\ /Febuild\pointer_test.exe src\shake.cpp src\pointer.cpp test\pointer_test.cpp /link build\pointer\island.res || exit /b 1
build\pointer_test.exe
