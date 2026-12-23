@echo off
rem Builds build\lyrics_test.exe (the lyrics against a small server of its own on 127.0.0.1) and runs it. Exit code 1 on
rem any failure. Nothing goes to the real service; its folders are under build\lyrics\.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\lyrics mkdir build\lyrics
cl /nologo /std:c++20 /EHsc /MT /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fobuild\lyrics\ /Febuild\lyrics_test.exe src\lyrics.cpp test\lyrics_test.cpp || exit /b 1
build\lyrics_test.exe %*
