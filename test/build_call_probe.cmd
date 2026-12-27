@echo off
rem Builds build\call_probe.exe: a probe that only reads. It logs how an incoming WhatsApp or Discord call looks to
rem another program. Nothing is run here: build\call_probe.exe ^<log file^> [minutes]   or   build\call_probe.exe --selftest
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\call_probe mkdir build\call_probe
rc /nologo /fo build\call_probe\island.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp /Fobuild\call_probe\ /Febuild\call_probe.exe test\call_probe.cpp /link build\call_probe\island.res || exit /b 1
