@echo off
setlocal
rem Runs editor automation tests headless with the engine's bundled Python, the AnimGenOffline tests by default.
rem Run it from a project directory, or pass --project <path to .uproject>. Quote a filter that contains ^ or +.
rem Example: RunAutomationTests.bat "^Animation.AnimGenOffline.Core.+^MyGenerator" --project D:\Work\MyGame\MyGame.uproject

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
"%PYTHON_EXE%" "%~dp0run_automation_tests.py" %*
exit /b %ERRORLEVEL%

:no_engine
echo No engine root with the bundled Python was found above %~dp0
exit /b 2
