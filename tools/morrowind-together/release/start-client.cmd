@echo off
setlocal
cd /d "%~dp0"
if "%~1"=="" (
  echo Usage: start-client.cmd PlayerName [ServerIPv4]
  exit /b 1
)
set "OSG_LIBRARY_PATH=%~dp0osgPlugins-3.6.5"
set "MT_ADDRESS=%~2"
if not defined MT_ADDRESS set "MT_ADDRESS=127.0.0.1"
tes3mp.exe --mt-server-address "%MT_ADDRESS%" --mt-session-port 25565 --mt-player-name "%~1" --resources "%~dp0resources"
exit /b %errorlevel%
