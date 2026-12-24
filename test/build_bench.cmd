@echo off
rem The bench: builds the measured island from a source folder and measures it in
rem four states, 5 runs, about 27 minutes. It waits for the bench's lock, needs the PC left alone for 10 minutes, and
rem closes the owner's island for as long as it runs. See bench.ps1 and bench.cpp.
rem   test\build_bench.cmd -Name <variant> [-Source <folder>] [-Exe <bench_island.exe>] [-Commit <text>] [-Runs 5]
rem "--driver <folder>" is bench.ps1's own call back: it only builds <folder>\bench.exe.
if "%~1"=="--driver" goto driver
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0bench.ps1" %*
exit /b %errorlevel%

:driver
setlocal
set "DRIVER=%~3"
if not defined DRIVER set "DRIVER=bench.cpp"
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
cl /nologo /std:c++20 /EHsc /MT /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fo"%~2\\" /Fe"%~2\bench.exe" test\%DRIVER% /link /MANIFEST:NO || exit /b 1
