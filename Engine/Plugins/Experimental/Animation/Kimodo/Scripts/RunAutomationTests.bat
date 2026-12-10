@echo off
setlocal
rem Runs the Kimodo editor automation tests headless through the AnimGenOffline test runner, which Kimodo
rem builds on. Run it from a project directory, or pass --project <path to .uproject>.
rem Pass a filter as the first argument to run something else, for example "^Animation.AnimGenOffline.Core.+^Animation.AnimGenOffline.Kimodo." for both plugins.

set "RUNNER=%~dp0..\..\AnimGenOffline\Scripts\run_automation_tests.py"
if not exist "%RUNNER%" (
	echo The AnimGenOffline plugin with its Scripts\run_automation_tests.py was not found next to Kimodo.
	exit /b 2
)

set "SEARCH_DIR=%~dp0"
:find_engine
if exist "%SEARCH_DIR%Engine\Source\ThirdParty\Python3\PythonVersions.bat" goto found_engine
for %%I in ("%SEARCH_DIR%..") do set "PARENT_DIR=%%~fI\"
if /I "%PARENT_DIR%"=="%SEARCH_DIR%" goto no_engine
set "SEARCH_DIR=%PARENT_DIR%"
goto find_engine

:found_engine
rem The engine's Python at the version PythonVersions.txt selects
call "%SEARCH_DIR%Engine\Source\ThirdParty\Python3\PythonVersions.bat" Win64 >nul
if errorlevel 1 exit /b 2
set "PYTHON=%PYTHON_EXE%"

rem A first argument that is empty or an option means no filter was given, so the Kimodo tests run.
set "FIRST_ARG=%~1"
if "%FIRST_ARG%"=="" goto default_filter
if "%FIRST_ARG:~0,1%"=="-" goto default_filter
"%PYTHON%" "%RUNNER%" %*
exit /b %ERRORLEVEL%

:default_filter
"%PYTHON%" "%RUNNER%" "^Animation.AnimGenOffline.Kimodo." %*
exit /b %ERRORLEVEL%

:no_engine
echo No engine root with the bundled Python was found above %~dp0
exit /b 2
