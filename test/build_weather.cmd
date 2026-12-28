@echo off
rem Builds build\weather_test.exe (the weather against a small server of its own on 127.0.0.1, and the settings) and runs
rem it. Exit code 1 on any failure. Windows is not asked for the place and nothing goes off this PC.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\weather mkdir build\weather
rc /nologo /fo build\weather\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\weather\ /Febuild\weather_test.exe src\post.cpp src\weather.cpp test\weather_test.cpp /link build\weather\island.res || exit /b 1
build\weather_test.exe %*
