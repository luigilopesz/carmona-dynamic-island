@echo off
rem Builds build\island.exe: the whole island in one file.
setlocal
cd /d "%~dp0"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\island mkdir build\island
rc /nologo /fo build\island\island.res src\island.rc || exit /b 1
cl /nologo /std:c++20 /EHsc /MT /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fobuild\island\ /Febuild\island.exe src\main.cpp src\app.cpp src\claude.cpp src\demo.cpp src\library.cpp src\logic.cpp src\lyrics.cpp src\render.cpp src\shape.cpp src\sound.cpp src\spotify.cpp src\window.cpp /link /SUBSYSTEM:WINDOWS /MANIFEST:NO build\island\island.res || exit /b 1
