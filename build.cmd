@echo off
rem Builds build\island.exe: the whole island in one file.
setlocal
cd /d "%~dp0"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\island mkdir build\island
rem src\cl.rsp and src\link.txt are the options of the program and of every test: cl reads the first, link.exe the
rem LINK variable. The C library is the one Windows has (ucrtbase.dll); the C++ runtime stays in the file.
rc /nologo /fo build\island\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\island\ /Febuild\island.exe src\main.cpp src\app.cpp src\asks.cpp src\assistant.cpp src\calls.cpp src\claude.cpp src\demo.cpp src\dictation.cpp src\hands.cpp src\keys.cpp src\library.cpp src\login.cpp src\logic.cpp src\lyrics.cpp src\meetings.cpp src\pointer.cpp src\post.cpp src\render.cpp src\ring.cpp src\shake.cpp src\shape.cpp src\shots.cpp src\signals.cpp src\sound.cpp src\spotify.cpp src\update.cpp src\weather.cpp src\whatsapp.cpp src\window.cpp /link /SUBSYSTEM:WINDOWS build\island\island.res || exit /b 1
