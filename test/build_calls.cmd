@echo off
rem Builds build\calls\calls_test.exe (a WhatsApp call that rings, against a made-up WhatsApp) and runs it. Exit code 1
rem on any failure. The made-up window lies far outside the desk: nothing is shown, and the owner's WhatsApp is not
rem looked into. With --measure it prints the numbers instead. The island's own App is in it too, for the part "joins".
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\calls mkdir build\calls
rc /nologo /fo build\calls\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /MP4 /Fobuild\calls\ /Febuild\calls\calls_test.exe src\app.cpp src\asks.cpp src\assistant.cpp src\calls.cpp src\claude.cpp src\demo.cpp src\dictation.cpp src\hands.cpp src\keys.cpp src\library.cpp src\login.cpp src\logic.cpp src\lyrics.cpp src\meetings.cpp src\pointer.cpp src\post.cpp src\render.cpp src\ring.cpp src\shake.cpp src\shape.cpp src\shots.cpp src\signals.cpp src\sound.cpp src\spotify.cpp src\update.cpp src\weather.cpp src\whatsapp.cpp src\window.cpp test\calls_test.cpp /link build\calls\island.res || exit /b 1
if "%~1"=="build" exit /b 0
build\calls\calls_test.exe %*
if errorlevel 1 exit /b 1
rem the whole test is five runs, each within its minute: then the running call, its window minimised, and the join with
rem the island's own program, in two parts
if "%~1"=="" (
    build\calls\calls_test.exe runs || exit /b 1
    build\calls\calls_test.exe minimised || exit /b 1
    build\calls\calls_test.exe joins || exit /b 1
    build\calls\calls_test.exe endings
)
