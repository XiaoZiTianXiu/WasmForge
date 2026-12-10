@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0UBACloud.ps1" %*
exit /b %ERRORLEVEL%
