@echo off
rem Pearl (Redmi Note 12T Pro, MT6895/MT6896) read-only hardware info collector.
rem Only reads Windows state and writes the report file; no driver/device/
rem firmware/registry modifications are performed.
setlocal
set "SCRIPT=%~dp0CollectPearlInfo.ps1"
set "OUT=%~1"
if not exist "%SCRIPT%" (
  echo Missing "%SCRIPT%"
  exit /b 1
)
if "%OUT%"=="" (
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%SCRIPT%"
) else (
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%SCRIPT%" -OutFile "%OUT%"
)
exit /b %ERRORLEVEL%
