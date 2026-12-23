@echo off
rem Builds build\live_test.exe (the real program without main.cpp) and runs it.
rem Arguments are passed on: --real, --pictures <folder>, --smooth. It starts build\island.exe once, so build.cmd goes first.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\live mkdir build\live
rc /nologo /fo build\live\island.res src\island.rc || exit /b 1
cl /nologo /std:c++20 /EHsc /MT /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fobuild\live\ /Febuild\live_test.exe src\app.cpp src\claude.cpp src\demo.cpp src\library.cpp src\logic.cpp src\lyrics.cpp src\render.cpp src\shape.cpp src\sound.cpp src\spotify.cpp src\window.cpp test\live_test.cpp /link /MANIFEST:NO build\live\island.res || exit /b 1
build\live_test.exe %*
