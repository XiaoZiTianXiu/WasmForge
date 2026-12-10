@echo off

setlocal ENABLEDELAYEDEXPANSION

REM This script optionally takes a single argument, representing the path to the desired Python
REM virtual environment directory. If omitted, it defaults to the value of %_defaultVenvDir%.
REM
REM Additionally, in the case where no argument was provided, pause on errors, in case the user
REM double-clicked the batch file and we don't want the console window to vanish inexplicably.
REM Otherwise, we exit immediately.

set _Args=%*

set _switchboardDir=%~dp0
REM pushd and %CD% are used to normalize the relative path to a shorter absolute path.
pushd "%~dp0..\..\..\..\.."
set _engineDir=%CD%
rem The engine's Python at the version PythonVersions.txt selects
call "%_engineDir%\Source\ThirdParty\Python3\PythonVersions.bat" Win64 >nul
set _enginePythonPlatformDir=%PYTHON_BIN_DIR%
set _defaultVenvDir=%_engineDir%\Extras\ThirdPartyNotUE\SwitchboardThirdParty\Python
popd

if "%~1"=="" goto:defaultenv
if "%~1"=="--defaultenv" goto:defaultenv

    set _bUsingDefaultVenv=
    set _venvDir=%~1
    echo Using provided path for Python virtual environment (!_venvDir!^)

    goto:fi_env

:defaultenv

    set _bUsingDefaultVenv=1
    set _venvDir=%_defaultVenvDir%
    echo Using DEFAULT path for Python virtual environment (%_defaultVenvDir%^)

:fi_env

call:main

endlocal
goto:eof

::------------------------------------------------------------------------------
:main

call:check_venv
if defined _venvSetupReason (
    echo !_venvSetupReason!
    call "%_enginePythonPlatformDir%\python.exe" "%~dp0\sb_setup.py" install --venv-dir="%_venvDir%"
    if !ERRORLEVEL! NEQ 0 (
        echo Installation failed with non-zero exit code^^^!
        if defined _bUsingDefaultVenv ( pause )
        exit /B !ERRORLEVEL!
    )
)

call:start_sb

goto:eof

::------------------------------------------------------------------------------
:check_venv

REM Sets _venvSetupReason when the virtual environment needs (re)installing: it is missing, or it
REM doesn't run the engine's Python version, as when it was made from the Python before an engine
REM Python upgrade, which it can no longer start once that Python is removed. The environment's own
REM interpreter answers, which fails when its Python is gone.

set _venvSetupReason=
if not exist "%_venvDir%\Scripts\pythonw.exe" (
    set "_venvSetupReason=Performing Switchboard first-time setup"
    goto:eof
)

"%_venvDir%\Scripts\python.exe" -c "import sys; sys.exit(not sys.version.startswith('%PYTHON_VERSION%.'))" >nul 2>&1
if errorlevel 1 set "_venvSetupReason=Reinstalling Switchboard for the engine's Python %PYTHON_VERSION%"
goto:eof

::------------------------------------------------------------------------------
:start_sb

set PYTHONPATH=%_switchboardDir%;%PYTHONPATH%

start "Switchboard" /D "%_switchboardDir%" "%_venvDir%\Scripts\pythonw.exe" -m switchboard %_Args%
if %ERRORLEVEL% NEQ 0 (
    echo Failed to launch Switchboard^!
    if defined _bUsingDefaultVenv ( pause )
    exit /B %ERRORLEVEL%
)
