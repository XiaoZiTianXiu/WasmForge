@echo off

if not exist env (
	rem The engine's Python at the version PythonVersions.txt selects
	call ..\..\ThirdParty\Python3\PythonVersions.bat Win64 >nul
	call "%%PYTHON_EXE%%" -m venv env
)

call .\env\Scripts\activate.bat

python -m pip install --upgrade pip
pip install -r requirements.txt
if %ERRORLEVEL% NEQ 0 (
	rmdir /s /q env
	exit %ERRORLEVEL%
)
