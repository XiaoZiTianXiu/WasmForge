@echo off
REM Copyright Epic Games, Inc. All Rights Reserved.
REM Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
REM -----------------------------------------------
REM UnrealAssetStringifyInstall.bat
REM Batch file that runs UnrealAssetStringifyInstall.py
REM -----------------------------------------------

setlocal
set SCRIPT_DIR=%~dp0

REM Normalize path (remove trailing backslash)
if "%SCRIPT_DIR:~-1%"=="\" set SCRIPT_DIR=%SCRIPT_DIR:~0,-1%

rem The engine's Python at the version PythonVersions.txt selects (sets PYTHON_EXE)
call "%SCRIPT_DIR%\..\..\..\..\Source\ThirdParty\Python3\PythonVersions.bat" Win64 >nul
if errorlevel 1 exit /b 1
set SCRIPT_PATH=%SCRIPT_DIR%\UnrealAssetStringifyInstall.py

"%PYTHON_EXE%" "%SCRIPT_PATH%"
pause

endlocal