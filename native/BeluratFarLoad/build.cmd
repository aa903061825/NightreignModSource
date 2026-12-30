@echo off
setlocal
cd /d "%~dp0"
set "TMP=%CD%"
set "TEMP=%CD%"
set "VSCMD_SKIP_SENDTELEMETRY=1"
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%i"
call "%vs%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set flags=/nologo /O2 /W4 /WX /MT /EHsc /std:c++20 /utf-8 /permissive-
ml64 /nologo /c gates.asm || exit /b 1
cl %flags% /LD farload.cpp gates.obj bcrypt.lib user32.lib /link /out:BeluratFarLoad.dll /incremental:no || exit /b 1
dumpbin /nologo /dependents BeluratFarLoad.dll > dependencies.txt || exit /b 1
if /i not "%~1"=="check" exit /b 0
:fixture
if "%~2"=="" exit /b 2
ml64 /nologo /c exercise.asm || exit /b 1
cl %flags% check.cpp gates.obj exercise.obj bcrypt.lib /link /out:check.exe /incremental:no || exit /b 1
".\check.exe" "%~2"
exit /b %errorlevel%
