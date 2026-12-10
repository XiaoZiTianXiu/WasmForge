@echo off

set engine_path=%~dp0..\..\..\..\..\..

rem The engine's Python at the version PythonVersions.txt selects
call "%engine_path%\Source\ThirdParty\Python3\PythonVersions.bat" Win64 >nul
if errorlevel 1 exit /b 1
"%PYTHON_EXE%" %~dp0CreateMultilanguageInstaller.py "%engine_path%" %1
