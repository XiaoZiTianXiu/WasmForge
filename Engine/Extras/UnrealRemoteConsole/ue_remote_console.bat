@echo off
setlocal enableextensions

rem ue_remote_console.bat -- one-click launcher.
rem First run: creates .venv\ next to this script and installs requirements.txt.
rem Later runs: fast path straight to the tool (stamp compare via fc).

set "SCRIPT_DIR=%~dp0"
if "%SCRIPT_DIR:~-1%"=="\" set "SCRIPT_DIR=%SCRIPT_DIR:~0,-1%"

set "VENV_DIR=%SCRIPT_DIR%\.venv"
set "VENV_PY=%VENV_DIR%\Scripts\python.exe"
set "REQ=%SCRIPT_DIR%\requirements.txt"
set "STAMP=%VENV_DIR%\.requirements.stamp"
set "MAIN=%SCRIPT_DIR%\ue_remote_console.py"

if exist "%VENV_PY%" if exist "%STAMP%" (
    fc /b "%REQ%" "%STAMP%" >nul 2>&1
    if not errorlevel 1 goto run
)

call :find_python
if not defined BOOT_PY (
    echo [ue_remote_console] ERROR: No Python interpreter found. 1>&2
    echo Install Python 3.9+ from https://www.python.org or run from within a UE tree. 1>&2
    exit /b 1
)

if not exist "%VENV_PY%" (
    echo [ue_remote_console] Creating virtual environment in .venv ...
    %BOOT_PY% -m venv "%VENV_DIR%"
    if errorlevel 1 (
        echo [ue_remote_console] ERROR: Failed to create venv with %BOOT_PY%. 1>&2
        exit /b 1
    )
)

echo [ue_remote_console] Installing requirements ...
"%VENV_PY%" -m pip install --disable-pip-version-check -q -r "%REQ%"
if errorlevel 1 (
    echo [ue_remote_console] ERROR: pip install failed. 1>&2
    exit /b 1
)

copy /y "%REQ%" "%STAMP%" >nul

:run
"%VENV_PY%" "%MAIN%" %*
exit /b %errorlevel%


:find_python
rem Prefer UE bundled python (script lives at Engine\Extras\UnrealRemoteConsole), at the version PythonVersions.txt selects.
set "BOOT_PY="
set "UE_PY="
set "UE_PYV=%SCRIPT_DIR%\..\..\Source\ThirdParty\Python3\PythonVersions.bat"
if not exist "%UE_PYV%" goto find_python_path
call "%UE_PYV%" Win64 >nul
if not errorlevel 1 set "UE_PY=%PYTHON_EXE%"
if defined UE_PY if exist "%UE_PY%" (
    set BOOT_PY="%UE_PY%"
    goto :eof
)
:find_python_path
where /q py && (
    set BOOT_PY=py -3
    goto :eof
)
where /q python && (
    set BOOT_PY=python
    goto :eof
)
where /q python3 && (
    set BOOT_PY=python3
    goto :eof
)
goto :eof
