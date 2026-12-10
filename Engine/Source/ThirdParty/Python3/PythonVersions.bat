@echo off
rem Copyright Epic Games, Inc. All Rights Reserved.
rem
rem Resolves where a Python version lives in the engine tree, from PythonVersions.txt next to this file.
rem Scripts call this instead of building Python paths themselves.
rem
rem Usage: call PythonVersions.bat [<major.minor>] <Win64|WinArm64>
rem   With no version, uses DEFAULT_<platform> from PythonVersions.txt, else DEFAULT.
rem
rem Sets PYTHON_VERSION, PYTHON_TAG (e.g. 313), PYTHON_DIR (folder under Python3), PYTHON_ABI,
rem PYTHON_PLATFORM, PYTHON_BIN_DIR, PYTHON_BIN_REL (PYTHON_BIN_DIR relative to Engine), PYTHON_SDK_DIR,
rem PYTHON_EXE, PYTHON_INCLUDE, PYTHON_LIB, PYTHON_STABLE_LIB and PYTHON_DLL. Returns 1 with a message for an unknown version or platform.

set "PYV_FILE=%~dp0PythonVersions.txt"
set "PYV_VER="
set "PYV_PLAT=%~1"
if not "%~2"=="" (
	set "PYV_VER=%~1"
	set "PYV_PLAT=%~2"
)

if /I not "%PYV_PLAT%"=="Win64" if /I not "%PYV_PLAT%"=="WinArm64" (
	echo PythonVersions.bat: unknown platform "%PYV_PLAT%". Use Win64 or WinArm64.
	exit /B 1
)
if not exist "%PYV_FILE%" (
	echo PythonVersions.bat: "%PYV_FILE%" is missing.
	exit /B 1
)

for /f "usebackq eol=# tokens=1,* delims==" %%A in ("%PYV_FILE%") do set "PYV_KEY_%%A=%%B"

if "%PYV_VER%"=="" call set "PYV_VER=%%PYV_KEY_DEFAULT_%PYV_PLAT%%%"
if "%PYV_VER%"=="" set "PYV_VER=%PYV_KEY_DEFAULT%"

set "PYTHON_DIR="
call set "PYTHON_DIR=%%PYV_KEY_DIR_%PYV_VER%%%"
if "%PYTHON_DIR%"=="" (
	echo PythonVersions.bat: Python "%PYV_VER%" isn't listed in "%PYV_FILE%". Add a DIR_%PYV_VER% line first.
	exit /B 1
)
set "PYTHON_ABI="
call set "PYTHON_ABI=%%PYV_KEY_ABI_%PYV_VER%%%"
if "%PYTHON_ABI%"=="" set "PYTHON_ABI=versioned"

for %%I in ("%~dp0..\..\..") do set "PYV_ENGINE=%%~fI"
set "PYV_SUB=%PYTHON_DIR%\%PYV_PLAT%"
if "%PYTHON_DIR%"=="." set "PYV_SUB=%PYV_PLAT%"

set "PYTHON_VERSION=%PYV_VER%"
set "PYTHON_TAG=%PYV_VER:.=%"
set "PYTHON_PLATFORM=%PYV_PLAT%"
set "PYTHON_BIN_REL=Binaries\ThirdParty\Python3\%PYV_SUB%"
set "PYTHON_BIN_DIR=%PYV_ENGINE%\%PYTHON_BIN_REL%"
set "PYTHON_SDK_DIR=%PYV_ENGINE%\Source\ThirdParty\Python3\%PYV_SUB%"
set "PYTHON_EXE=%PYTHON_BIN_DIR%\python.exe"
set "PYTHON_DLL=%PYTHON_BIN_DIR%\python%PYTHON_TAG%.dll"
set "PYTHON_INCLUDE=%PYTHON_SDK_DIR%\include"
set "PYTHON_LIB=%PYTHON_SDK_DIR%\libs\python%PYTHON_TAG%.lib"
set "PYTHON_STABLE_LIB=%PYTHON_SDK_DIR%\libs\python3.lib"
exit /B 0
