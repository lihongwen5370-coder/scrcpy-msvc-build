@echo off
setlocal

set DIR=%~dp0
set NODEW=%DIR%nodew.exe
set NODE=%DIR%node.exe
set LAUNCHER=%DIR%scrcpy-launcher.js

if exist "%NODEW%" (
  "%NODEW%" "%LAUNCHER%" %*
  exit /b %errorlevel%
)

if exist "%NODE%" (
  "%NODE%" "%LAUNCHER%" %*
  exit /b %errorlevel%
)

node "%LAUNCHER%" %*
