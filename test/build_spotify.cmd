@echo off
rem Builds build\spotify_test.exe and runs it. Arguments are passed on: group names (only those), --pictures <folder>,
rem --owner (reads the Spotify that is running, never controls it).
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\spotify mkdir build\spotify
cl /nologo /std:c++20 /EHsc /MT /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fobuild\spotify\ /Febuild\spotify_test.exe src\spotify.cpp test\spotify_test.cpp || exit /b 1
build\spotify_test.exe %*
