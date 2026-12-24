@echo off
rem Builds build\render_demo.exe: the window, shape and drawing code with hand-made frames.
setlocal
cd /d "%~dp0.."
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
if not exist build mkdir build
rc /nologo /fo build\render_demo.res src\island.rc || exit /b 1
set /p LINK=<src\link.txt
cl @src\cl.rsp src\demo.cpp src\logic.cpp src\render.cpp src\shape.cpp src\window.cpp test\render_demo.cpp /Fobuild\ /Febuild\render_demo.exe /link build\render_demo.res || exit /b 1
