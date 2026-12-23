@echo off
rem Builds build\readme_shots.exe: the island of the README's pictures, on a window that is never shown. Then
rem   build\readme_shots.exe build\readme
rem   python docs\readme\make.py
setlocal
cd /d "%~dp0.."
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual C++ build tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build\readme_obj mkdir build\readme_obj
> build\readme_obj\font.rc echo INTER RCDATA "../../assets/fonts/Inter[opsz,wght].ttf"
rc /nologo /fo build\readme_obj\font.res build\readme_obj\font.rc || exit /b 1
rem render.cpp is not in this list: readme_shots.cpp includes it
cl /nologo /std:c++20 /EHsc /MT /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fobuild\readme_obj\ /Febuild\readme_shots.exe src\demo.cpp src\logic.cpp src\shape.cpp test\readme_shots.cpp /link build\readme_obj\font.res || exit /b 1
