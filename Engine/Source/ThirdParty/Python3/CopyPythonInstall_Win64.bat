@echo off
setlocal EnableExtensions EnableDelayedExpansion

rem Copyright Epic Games, Inc. All Rights Reserved.
rem
rem Installs an official python.org Windows build of Python into the engine tree, from its NuGet package
rem (python for Win64, pythonarm64 for WinArm64). The folders it fills come from PythonVersions.txt through
rem PythonVersions.bat, so add the version's DIR_ line there first.
rem   runtime:          Engine/Binaries/ThirdParty/Python3/<dir>/<platform>  (everything but include, libs and Doc)
rem   headers and libs: Engine/Source/ThirdParty/Python3/<dir>/<platform>    (include, and libs/python3.lib + python3XY.lib)
rem Both are deleted and refilled, so other versions and platforms are left alone.
rem The package is downloaded to and extracted in Python3/Intermediate/NuGet/<package>.<version>, which is replaced on each run.

set SCRIPT_NAME=%~n0%~x0
set SCRIPT_DIR=%~dp0

set PY_FULL_VERSION=
set PY_PLATFORM=
set PY_CLEAN_ONLY=0
:parse_args
if "%~1"=="" goto args_done
if /I "%~1"=="--clean" (
	set PY_CLEAN_ONLY=1
) else if /I "%~1"=="Win64" (
	set PY_PLATFORM=Win64
) else if /I "%~1"=="WinArm64" (
	set PY_PLATFORM=WinArm64
) else if /I "%~1"=="-h" (
	goto usage
) else if /I "%~1"=="--help" (
	goto usage
) else if "!PY_FULL_VERSION!"=="" (
	set PY_FULL_VERSION=%~1
) else (
	echo Unexpected argument: %~1
	goto usage
)
shift
goto parse_args
:args_done

if "%PY_FULL_VERSION%"=="" goto usage

rem Without a platform argument, use the machine's own architecture.
if "%PY_PLATFORM%"=="" (
	set PY_PLATFORM=Win64
	if /I "%PROCESSOR_ARCHITECTURE%"=="ARM64" set PY_PLATFORM=WinArm64
	if /I "%PROCESSOR_ARCHITEW6432%"=="ARM64" set PY_PLATFORM=WinArm64
)

set PY_PACKAGE=python
if "%PY_PLATFORM%"=="WinArm64" set PY_PACKAGE=pythonarm64

rem The major.minor version selects the folders.
for /f "tokens=1,2 delims=." %%A in ("%PY_FULL_VERSION%") do set PY_MAJOR_MINOR=%%A.%%B
call "%SCRIPT_DIR%PythonVersions.bat" %PY_MAJOR_MINOR% %PY_PLATFORM%
if errorlevel 1 exit /B 1

set PY_WORK_DIR=%SCRIPT_DIR%Intermediate\NuGet\%PY_PACKAGE%.%PY_FULL_VERSION%

echo Python %PY_FULL_VERSION% for %PY_PLATFORM% (package %PY_PACKAGE%)
echo     runtime:  %PYTHON_BIN_DIR%
echo     SDK:      %PYTHON_SDK_DIR%
echo     download: %PY_WORK_DIR%

if %PY_CLEAN_ONLY%==1 (
	call :delete_dirs "%PYTHON_BIN_DIR%" "%PYTHON_SDK_DIR%" "%PY_WORK_DIR%" || exit /B 1
	echo [!time!] Cleaned. Nothing was installed.
	exit /B 0
)

rem Download and check the package first, so a failed download leaves the installed version in place.
call :delete_dirs "%PY_WORK_DIR%" || exit /B 1
mkdir "%PY_WORK_DIR%"
set PY_NUPKG=%PY_WORK_DIR%\%PY_PACKAGE%.%PY_FULL_VERSION%.nupkg
set PY_URL=https://api.nuget.org/v3-flatcontainer/%PY_PACKAGE%/%PY_FULL_VERSION%/%PY_PACKAGE%.%PY_FULL_VERSION%.nupkg
echo [!time!] Downloading %PY_URL%
powershell -NoProfile -Command "$ProgressPreference='SilentlyContinue'; try { Invoke-WebRequest -UseBasicParsing -Uri '%PY_URL%' -OutFile '%PY_NUPKG%' } catch { exit 1 }"
if errorlevel 1 (
	echo Download failed. Check the version exists: https://www.nuget.org/packages/%PY_PACKAGE%
	exit /B 1
)
for /f "usebackq delims=" %%H in (`powershell -NoProfile -Command "(Get-FileHash -Algorithm SHA256 '%PY_NUPKG%').Hash"`) do set PY_NUPKG_SHA256=%%H
echo [!time!] SHA-256 %PY_NUPKG_SHA256%

echo [!time!] Extracting
pushd "%PY_WORK_DIR%"
"%SystemRoot%\System32\tar.exe" -xf "%PY_NUPKG%"
set PY_TAR_RESULT=%errorlevel%
popd
if not %PY_TAR_RESULT%==0 (
	echo Extracting %PY_NUPKG% failed.
	exit /B 1
)
set PY_PACKAGE_DIR=%PY_WORK_DIR%\tools
if not exist "%PY_PACKAGE_DIR%\python.exe" (
	echo %PY_PACKAGE_DIR%\python.exe is missing; the package layout isn't what this script expects.
	exit /B 1
)
if not exist "%PY_PACKAGE_DIR%\python%PYTHON_TAG%.dll" (
	echo %PY_PACKAGE_DIR%\python%PYTHON_TAG%.dll is missing; package %PY_FULL_VERSION% isn't Python %PYTHON_VERSION%.
	exit /B 1
)

rem Replace this version's runtime and SDK folders.
call :delete_dirs "%PYTHON_BIN_DIR%" "%PYTHON_SDK_DIR%" || exit /B 1

echo [!time!] Copying the runtime
robocopy "%PY_PACKAGE_DIR%" "%PYTHON_BIN_DIR%" /S /XD include libs Doc __pycache__ /XF *.pyc /NFL /NDL /NJH /NJS /NP
if errorlevel 8 goto copy_failed
echo [!time!] Copying headers
robocopy "%PY_PACKAGE_DIR%\include" "%PYTHON_INCLUDE%" /S /NFL /NDL /NJH /NJS /NP
if errorlevel 8 goto copy_failed
echo [!time!] Copying import libraries
robocopy "%PY_PACKAGE_DIR%\libs" "%PYTHON_SDK_DIR%\libs" python3.lib python%PYTHON_TAG%.lib /NFL /NDL /NJH /NJS /NP
if errorlevel 8 goto copy_failed

rem Run the interpreter when this machine can (an x64 machine can't run the ARM64 build).
set PY_HOST_PLATFORM=Win64
if /I "%PROCESSOR_ARCHITECTURE%"=="ARM64" set PY_HOST_PLATFORM=WinArm64
if /I "%PROCESSOR_ARCHITEW6432%"=="ARM64" set PY_HOST_PLATFORM=WinArm64
if /I "%PY_PLATFORM%"=="%PY_HOST_PLATFORM%" (
	"%PYTHON_EXE%" --version
	if errorlevel 1 (
		echo "%PYTHON_EXE%" doesn't run.
		exit /B 1
	)
) else (
	echo [!time!] Not running the %PY_PLATFORM% interpreter on this %PY_HOST_PLATFORM% machine; check it on a %PY_PLATFORM% device.
)
echo [!time!] Installed Python %PY_FULL_VERSION% for %PY_PLATFORM%. Record the package SHA-256 above.
exit /B 0

:copy_failed
echo Copying failed (robocopy exit code %errorlevel%).
exit /B 1

:delete_dirs
rem Deletes each folder given that exists. Returns 1 if one can't be deleted.
if "%~1"=="" exit /B 0
if exist "%~1" (
	echo [!time!] Deleting %~1
	rmdir /S /Q "%~1"
	if exist "%~1" (
		echo Couldn't delete %~1. Close anything using it and try again.
		exit /B 1
	)
)
shift
goto delete_dirs

:usage
echo Installs a python.org Windows build of Python into the engine tree from its NuGet package.
echo.
echo Usage: %SCRIPT_NAME% ^<version^> [Win64^|WinArm64] [--clean]
echo.
echo     ^<version^>         Full NuGet version, e.g. 3.13.17. Its major.minor needs a DIR_ line in PythonVersions.txt.
echo     Win64, WinArm64   Platform to install. Without it, the machine's own architecture is used.
echo     --clean           Only delete that version's runtime and SDK folders and its download, then stop.
echo.
echo Examples:
echo     %SCRIPT_NAME% 3.13.17 Win64
echo     %SCRIPT_NAME% 3.13.17 WinArm64
echo     %SCRIPT_NAME% 3.13.17 WinArm64 --clean
exit /B 1
