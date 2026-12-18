@echo off
setlocal
set "NRCLI_ROOT=%~dp0"
set "NRCLI_EXE=%NRCLI_ROOT%dist\win-x64\nr-regulation.exe"
if not exist "%NRCLI_EXE%" (
  echo Missing published CLI: "%NRCLI_EXE%" 1>&2
  echo Run: powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%NRCLI_ROOT%Build.ps1" -Publish 1>&2
  exit /b 2
)
"%NRCLI_EXE%" %*
exit /b %ERRORLEVEL%
