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
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\live\ /Febuild\live_test.exe src\app.cpp src\asks.cpp src\assistant.cpp src\calls.cpp src\claude.cpp src\demo.cpp src\dictation.cpp src\hands.cpp src\keys.cpp src\library.cpp src\login.cpp src\logic.cpp src\lyrics.cpp src\meetings.cpp src\pointer.cpp src\post.cpp src\render.cpp src\ring.cpp src\shake.cpp src\shape.cpp src\shots.cpp src\signals.cpp src\sound.cpp src\spotify.cpp src\update.cpp src\weather.cpp src\whatsapp.cpp src\window.cpp test\live_test.cpp /link build\live\island.res || exit /b 1
build\live_test.exe %*
