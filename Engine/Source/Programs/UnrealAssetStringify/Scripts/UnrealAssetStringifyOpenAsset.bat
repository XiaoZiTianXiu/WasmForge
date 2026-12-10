@echo off
REM Copyright Epic Games, Inc. All Rights Reserved.
REM Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
REM -----------------------------------------------
REM UnrealAssetStringifyOpenAsset.bat
REM Batch file so that UnrealAssetStringifyOpenAsset.py can be run 
REM via explorer (e.g. Open With). If you need a change in behavior
REM here consider making it in the .py. Batch is difficult to maintain
REM -----------------------------------------------

setlocal
set SCRIPT_DIR=%~dp0

REM Normalize path (remove trailing backslash)
if "%SCRIPT_DIR:~-1%"=="\" set SCRIPT_DIR=%SCRIPT_DIR:~0,-1%

REM relative addressing of python and UnrealAssetStringifyOpenAsset.py:
rem The engine's Python at the version PythonVersions.txt selects (sets PYTHON_EXE)
call "%SCRIPT_DIR%\..\..\..\..\Source\ThirdParty\Python3\PythonVersions.bat" Win64 >nul
if errorlevel 1 exit /b 1
set SCRIPT_PATH=%SCRIPT_DIR%\UnrealAssetStringifyOpenAsset.py

REM Forward all arguments to Python
start "" /min "%PYTHON_EXE%" "%SCRIPT_PATH%" %*

endlocal