@echo off
rem Builds build\library_test.exe (the "+" against a small server of its own on 127.0.0.1) and runs it. Exit code 1 on
rem any failure. Nothing goes to Spotify and no browser is opened; its folders are under build\library\.
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\library mkdir build\library
cl /nologo /std:c++20 /EHsc /MT /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fobuild\library\ /Febuild\library_test.exe src\library.cpp test\library_test.cpp || exit /b 1
build\library_test.exe %*
