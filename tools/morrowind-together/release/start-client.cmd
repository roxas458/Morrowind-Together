@echo off
setlocal
cd /d "%~dp0"
if "%~1"=="" (
  echo Usage: start-client.cmd PlayerName
  exit /b 1
)
set "OSG_LIBRARY_PATH=%~dp0osgPlugins-3.6.5"
tes3mp.exe --mt-session-port 25565 --mt-player-name "%~1" --resources "%~dp0resources"
exit /b %errorlevel%
