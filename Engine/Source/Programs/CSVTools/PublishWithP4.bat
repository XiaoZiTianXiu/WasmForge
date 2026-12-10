@echo off
setlocal enabledelayedexpansion


for %%I in ("%~dp0..\..\..\Binaries\DotNET\CsvTools") do set "BinariesDir=%%~fI"
echo Binaries directory: %BinariesDir%

if not exist "%BinariesDir%" (
    echo CsvTools binaries folder not found:
    echo %BinariesDir%
    goto publishError
)

call .\Publish.bat
if errorlevel 1 goto publishError

p4 reconcile "%BinariesDir%\..."
if errorlevel 1 (
	echo Error with p4 reconcile
	goto publishError
)

p4 --field "Description=CSV Tools Binaries" --field "Files=" change -o | p4 change -i > tempP4Changeoutput.txt

REM Read the CL
For /F "delims=" %%L IN (tempP4Changeoutput.txt) DO (
  set "line=%%L"
  set "change=!line:Change =!"
  set "change=!change: created.=!"
)
echo Creating new CL: !change!
del tempP4ChangeOutput.txt

p4 reopen -c !change! "%BinariesDir%\..."
if errorlevel 1 (
	echo Error with p4 reopen
	goto publishError
)

echo Success

:publishError
EndLocal

