@echo off
setlocal

rem ## Unreal Engine - Create UnrealConsole distribution directory
rem ## Copyright Epic Games, Inc. All Rights Reserved.
rem ## Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
rem ##
rem ## This script is expecting to exist in the /Engine/Build/BatchFiles directory.
rem ##
rem ##     %1 is the output directory path
rem ##
rem ##   The UnrealConsole.exe to package is located from -project=:
rem ##     -project=<uproject> -> <ProjectDir>\Binaries\Win64\UnrealConsole.exe
rem ##     (no -project)       -> Engine\Binaries\Win64\UnrealConsole.exe
rem ##
rem ##   Options (any position):
rem ##     -build                 Build UnrealConsole (Win64 Development) before exporting.
rem ##     -project=<path.uproject>  Build/locate against a project. Also determines where the
rem ##                            built exe lands: <ProjectDir>\Binaries\Win64\UnrealConsole.exe.
rem ##     -force                 Delete the output directory even if the marker file check fails.

rem Capture the script directory BEFORE any `shift` runs. `shift` in
rem ParseArgs below shifts all positional parameters INCLUDING %0 — so by
rem the time we'd want %~dp0, %0 has been overwritten with whatever was %1.
rem Without this guard, `ExportUnrealConsole.bat C:\foo` ends up with
rem %0 == "C:\foo" and %~dp0 == "C:\", and ENGINEROOT becomes "C:\".
set "SCRIPT_DIR=%~dp0"

set "FORCE=0"
set "BUILD=0"
set "PROJECT="
set "POS1="
set "_WANT_PROJECT="
:ParseArgs
if "%~1" == "" goto :ArgsDone
set "ARG=%~1"
rem cmd treats '=' as an argument delimiter, so an unquoted `-project=X` arrives
rem as two params (`-project` then `X`). Handle `-project` as a flag that
rem consumes the NEXT token (covers `-project X` and the split `-project=X`),
rem and keep an inline `-project=` branch for the quoted `"-project=X"` form.
if defined _WANT_PROJECT (
    set "PROJECT=%ARG%"
    set "_WANT_PROJECT="
    shift
    goto :ParseArgs
)
if /I "%ARG%" == "-force" (
    set "FORCE=1"
) else if /I "%ARG%" == "/force" (
    set "FORCE=1"
) else if /I "%ARG%" == "--force" (
    set "FORCE=1"
) else if /I "%ARG%" == "-build" (
    set "BUILD=1"
) else if /I "%ARG%" == "/build" (
    set "BUILD=1"
) else if /I "%ARG%" == "--build" (
    set "BUILD=1"
) else if /I "%ARG%" == "-project" (
    set "_WANT_PROJECT=1"
) else if /I "%ARG%" == "--project" (
    set "_WANT_PROJECT=1"
) else if /I "%ARG%" == "/project" (
    set "_WANT_PROJECT=1"
) else if /I "%ARG:~0,9%" == "-project=" (
    set "PROJECT=%ARG:~9%"
) else if /I "%ARG:~0,10%" == "--project=" (
    set "PROJECT=%ARG:~10%"
) else if /I "%ARG:~0,9%" == "/project=" (
    set "PROJECT=%ARG:~9%"
) else if not defined POS1 (
    set "POS1=%ARG%"
) else (
    echo ERROR: Unexpected argument: "%~1"
    exit /B 1
)
shift
goto :ParseArgs
:ArgsDone

if defined _WANT_PROJECT (
    echo ERROR: -project requires a value ^(path to a .uproject^). 1>&2
    exit /B 1
)

if not defined POS1 (
    echo Usage: ExportUnrealConsole.bat ^<OutputDirectory^> [-build] [-project=^<path.uproject^>] [-force]
    exit /B 1
)

rem Normalize the project path to absolute (used for both the build invocation
rem and to derive the exe output location).
if defined PROJECT for %%F in ("%PROJECT%") do set "PROJECT=%%~fF"

for %%F in ("%POS1%") do set "OUTDIR=%%~fF"
for %%F in ("%SCRIPT_DIR%..\..") do set "ENGINEROOT=%%~fF"

rem The Python runtime's version and location come from Python3\PythonVersions.bat.
call "%ENGINEROOT%\Source\ThirdParty\Python3\PythonVersions.bat" Win64 || exit /B 1

rem Resolve where UnrealConsole.exe lives (and where -build will output it):
rem -project= -> <ProjectDir>\Binaries\Win64; otherwise the engine default.
rem Delayed expansion so the exe path can reference the project dir set on the line above.
setlocal EnableDelayedExpansion
if defined PROJECT (
    for %%F in ("!PROJECT!") do set "_PDIR=%%~dpF"
    set "_EXE=!_PDIR!Binaries\Win64\UnrealConsole.exe"
) else (
    set "_EXE=!ENGINEROOT!\Binaries\Win64\UnrealConsole.exe"
)
endlocal & set "UNREALCONSOLE_EXE=%_EXE%"

rem Refuse if OUTDIR overlaps the engine tree in either direction:
rem   (a) OUTDIR equals or is an ancestor of ENGINEROOT — rmdir wipes the engine
rem       (e.g. `.` while CWD is in the engine, the workspace root, `C:\`)
rem   (b) OUTDIR is inside the engine tree (descendant of ENGINEROOT) — rmdir
rem       destroys whatever happens to live at that subpath
rem
rem Normalize both paths to end with exactly one trailing '\' and check
rem whether either is a string-prefix of the other. Using normalized paths
rem (case-insensitive, because Windows paths are case-insensitive but cmd's
rem substring ops are case-sensitive) catches drive roots too — earlier
rem versions checked the char after the prefix in ENGINEROOT, which broke
rem for paths that already ended with a separator.
setlocal EnableDelayedExpansion
set "_O=!OUTDIR!"
set "_E=!ENGINEROOT!"
if "!_O:~-1!"=="\" set "_O=!_O:~0,-1!"
if "!_O:~-1!"=="/" set "_O=!_O:~0,-1!"
if "!_E:~-1!"=="\" set "_E=!_E:~0,-1!"
if "!_E:~-1!"=="/" set "_E=!_E:~0,-1!"
set "_O=!_O!\"
set "_E=!_E!\"
rem Compute strlens of both normalized paths.
set "_TMP=!_O!"
set "_OL=0"
for %%N in (4096 2048 1024 512 256 128 64 32 16 8 4 2 1) do (
    if not "!_TMP:~%%N,1!"=="" (
        set /a _OL+=%%N
        set "_TMP=!_TMP:~%%N!"
    )
)
set /a _OL+=1
set "_TMP=!_E!"
set "_EL=0"
for %%N in (4096 2048 1024 512 256 128 64 32 16 8 4 2 1) do (
    if not "!_TMP:~%%N,1!"=="" (
        set /a _EL+=%%N
        set "_TMP=!_TMP:~%%N!"
    )
)
set /a _EL+=1
set "_EngPrefix=!_E:~0,%_OL%!"
set "_OutPrefix=!_O:~0,%_EL%!"
set "_OutNorm=!_O!"
set "_EngNorm=!_E!"
endlocal & set "_EngPrefix=%_EngPrefix%" & set "_OutPrefix=%_OutPrefix%" & set "_OutNorm=%_OutNorm%" & set "_EngNorm=%_EngNorm%"
if /I "%_EngPrefix%"=="%_OutNorm%" (
    echo ERROR: Output directory "%OUTDIR%" equals or is an ancestor of the engine root "%ENGINEROOT%" - refusing. 1>&2
    set "_EngPrefix=" & set "_OutPrefix=" & set "_OutNorm=" & set "_EngNorm="
    exit /B 1
)
if /I "%_OutPrefix%"=="%_EngNorm%" (
    echo ERROR: Output directory "%OUTDIR%" is inside the engine tree "%ENGINEROOT%" - refusing. 1>&2
    set "_EngPrefix=" & set "_OutPrefix=" & set "_OutNorm=" & set "_EngNorm="
    exit /B 1
)
set "_EngPrefix=" & set "_OutPrefix=" & set "_OutNorm=" & set "_EngNorm="

rem --- Optional build (before preflight, so the freshly-built exe exists) ---
rem Build.bat lives beside this script. A -project= build outputs to the
rem project's Binaries\Win64 (already reflected in UNREALCONSOLE_EXE above);
rem an engine-only build outputs to Engine\Binaries\Win64.
if "%BUILD%" == "1" (
    echo.
    if defined PROJECT (
        echo === Building UnrealConsole ^(Win64 Development^) against "%PROJECT%" ===
        call "%SCRIPT_DIR%Build.bat" UnrealConsole Win64 Development -project="%PROJECT%"
    ) else (
        echo === Building UnrealConsole ^(Win64 Development, engine-only^) ===
        call "%SCRIPT_DIR%Build.bat" UnrealConsole Win64 Development
    )
    if errorlevel 1 (
        echo ERROR: UnrealConsole build failed. Aborting export. 1>&2
        exit /B 1
    )
)

rem Preflight: validate all source inputs exist BEFORE we touch %OUTDIR%. The
rem destructive rmdir below would otherwise wipe a previously-working export
rem and leave the user with a half-populated replacement once a copy fails.
set "_PREFLIGHT_FAIL=0"
call :RequireFile "%UNREALCONSOLE_EXE%"
call :RequireFile "%ENGINEROOT%\Binaries\Win64\tbbmalloc.dll"
call :RequireFile "%ENGINEROOT%\Binaries\Win64\tbb12.dll"
call :RequireFile "%ENGINEROOT%\Binaries\Win64\python%PYTHON_TAG%.dll"
call :RequireFile "%ENGINEROOT%\Binaries\Win64\embree4.dll"
call :RequireFile "%ENGINEROOT%\Binaries\Win64\oo2tex_win64_2.9.16.dll"
call :RequireDir  "%ENGINEROOT%\Binaries\ThirdParty\Ogg\Win64\VS2015"
call :RequireDir  "%ENGINEROOT%\Binaries\ThirdParty\Vorbis\Win64\VS2015"
call :RequireDir  "%ENGINEROOT%\Binaries\ThirdParty\ShaderConductor\Win64"
call :RequireDir  "%PYTHON_BIN_DIR%\DLLs"
call :RequireDir  "%PYTHON_BIN_DIR%\Lib"
call :RequireDir  "%ENGINEROOT%\Config"
call :RequireDir  "%ENGINEROOT%\Config\Windows"
call :RequireFile "%ENGINEROOT%\Binaries\Win64\UnrealPak.exe"
if "%_PREFLIGHT_FAIL%" NEQ "0" (
    echo ERROR: One or more required inputs are missing. Aborting before any
    echo        destructive changes to "%OUTDIR%".
    exit /B 1
)

if exist "%OUTDIR%" (
    if exist "%OUTDIR%\Engine\Programs\UnrealConsole\Content\Paks\UnrealConsole.pak" (
        rmdir /s /q "%OUTDIR%"
    ) else if "%FORCE%" == "1" (
        echo WARNING: Output directory "%OUTDIR%" exists but does not contain a previously exported UnrealConsole build.
        echo          -force specified; deleting anyway.
        rmdir /s /q "%OUTDIR%"
    ) else (
        echo ERROR: Output directory "%OUTDIR%" exists but does not contain a previously exported UnrealConsole build.
        echo        Expected marker file: Engine\Programs\UnrealConsole\Content\Paks\UnrealConsole.pak
        echo        Refusing to delete it. Choose a different output directory, remove it manually,
        echo        or re-run with -force to delete it anyway.
        exit /B 1
    )
)

echo Copying UnrealConsole files to: "%OUTDIR%"

mkdir "%OUTDIR%" 2>nul
(echo !*.py[cod] & echo !*.pak) > "%OUTDIR%\.gitignore"

rem --- Engine/Binaries/Win64 ---
set "BINOUT=%OUTDIR%\Engine\Binaries\Win64"
mkdir "%BINOUT%" 2>nul

copy /Y "%UNREALCONSOLE_EXE%"                            "%BINOUT%\" || exit /B 1
copy /Y "%ENGINEROOT%\Binaries\Win64\tbbmalloc.dll"       "%BINOUT%\" || exit /B 1
copy /Y "%ENGINEROOT%\Binaries\Win64\tbb12.dll"           "%BINOUT%\" || exit /B 1
copy /Y "%ENGINEROOT%\Binaries\Win64\python%PYTHON_TAG%.dll"       "%BINOUT%\" || exit /B 1
copy /Y "%ENGINEROOT%\Binaries\Win64\embree4.dll"         "%BINOUT%\" || exit /B 1
copy /Y "%ENGINEROOT%\Binaries\Win64\oo2tex_win64_2.9.16.dll" "%BINOUT%\" || exit /B 1
rem UE 5.9: 5.8's FBX module imports libfbxsdk.dll statically (UBT stages it beside the exe), and the
rem app-local VC++ runtime when the engine carries one (build images copy AutoSDK's 14.50 CRT there); without them the
rem exported exe exits 0xC0000135 before main.
for %%D in (libfbxsdk.dll msvcp140.dll msvcp140_1.dll msvcp140_2.dll vcruntime140.dll vcruntime140_1.dll) do (
    if exist "%ENGINEROOT%\Binaries\Win64\%%D" copy /Y "%ENGINEROOT%\Binaries\Win64\%%D" "%BINOUT%\" >nul || exit /B 1
)

robocopy "%ENGINEROOT%\Binaries\ThirdParty\Ogg\Win64\VS2015"           "%OUTDIR%\Engine\Binaries\ThirdParty\Ogg\Win64\VS2015"           libogg_64.dll /NJH /NJS /NFL /NDL
if %ERRORLEVEL% GEQ 8 ( echo ERROR: robocopy failed with exit code %ERRORLEVEL% & exit /B 1 )
robocopy "%ENGINEROOT%\Binaries\ThirdParty\Vorbis\Win64\VS2015"        "%OUTDIR%\Engine\Binaries\ThirdParty\Vorbis\Win64\VS2015"        libvorbis_64.dll libvorbisfile_64.dll /NJH /NJS /NFL /NDL
if %ERRORLEVEL% GEQ 8 ( echo ERROR: robocopy failed with exit code %ERRORLEVEL% & exit /B 1 )
robocopy "%ENGINEROOT%\Binaries\ThirdParty\ShaderConductor\Win64"      "%OUTDIR%\Engine\Binaries\ThirdParty\ShaderConductor\Win64"      dxil.dll dxcompiler.dll ShaderConductor.dll /NJH /NJS /NFL /NDL
if %ERRORLEVEL% GEQ 8 ( echo ERROR: robocopy failed with exit code %ERRORLEVEL% & exit /B 1 )

rem --- Python runtime (Engine\%PYTHON_BIN_REL%) ---
robocopy "%PYTHON_BIN_DIR%\DLLs" "%OUTDIR%\Engine\%PYTHON_BIN_REL%\DLLs" /E /NJH /NJS /NFL /NDL
if %ERRORLEVEL% GEQ 8 (
    echo ERROR: robocopy failed with exit code %ERRORLEVEL%
    exit /B 1
)
rem powershell -Command exits 0 even when a .NET exception is thrown inside the
rem script body unless we explicitly propagate the failure — wrap in try/catch
rem with $ErrorActionPreference='Stop' and an explicit non-zero exit so the
rem cmd-side %ERRORLEVEL% guard below actually detects failures.
rem
rem Pass paths via environment variables ($env:VAR) rather than splicing them
rem into a single-quoted PowerShell string. Inline substitution breaks if any
rem path contains a single quote, apostrophe, or backtick; env-var reads are
rem raw strings that handle every legal Windows path character.
set "_PY_LIB_DIR=%PYTHON_BIN_DIR%\Lib"
set "_PY_ZIP_OUT=%OUTDIR%\Engine\Binaries\Win64\python%PYTHON_TAG%.zip"
powershell -NoProfile -Command "$ErrorActionPreference='Stop'; try { Add-Type -Assembly System.IO.Compression.FileSystem; [System.IO.Compression.ZipFile]::CreateFromDirectory($env:_PY_LIB_DIR, $env:_PY_ZIP_OUT, [System.IO.Compression.CompressionLevel]::Fastest, $false) } catch { Write-Error $_; exit 1 }"
if %ERRORLEVEL% NEQ 0 (
    echo ERROR: ZipFile.CreateFromDirectory failed with exit code %ERRORLEVEL%
    exit /B 1
)
set "_PY_LIB_DIR="
set "_PY_ZIP_OUT="

rem --- Generate UnrealPak manifest for Config and Internationalization ---
set "MANIFEST=%TEMP%\UnrealConsolePak_Manifest.txt"
if exist "%MANIFEST%" del "%MANIFEST%"

rem - Disabled ICU in UnrealConsole - if we add it back, we will need this:
rem for /R "%ENGINEROOT%\Content\Internationalization\icudt64l" %%F in (*) do (
rem     call :WriteManifestEntry "%%~fF" "%ENGINEROOT%\Content\Internationalization\icudt64l" "../../../Engine/Content/Internationalization/icudt64l"
rem )

rem Put ">>" at the head of the line: cmd parses a digit immediately before
rem ">" as a stream descriptor, so a filename ending in a digit (e.g.
rem BaseEngine2.ini) with a trailing-redirect form would parse the digit as
rem "2>>" and silently redirect stderr instead of appending the manifest entry.
for /F "delims=" %%F in ('dir /B /A:-D "%ENGINEROOT%\Config\*"') do (
    >> "%MANIFEST%" echo "%ENGINEROOT%\Config\%%F" "../../../Engine/Config/%%F"
)

rem :WriteManifestEntry exits /B 1 if it detects a path that's not under the
rem base dir (sanity check inside the subroutine). cmd's `for ... do (call ...)`
rem does NOT propagate the subroutine's errorlevel out of the loop on its own,
rem so without the `|| set` here the failure is silently swallowed and we'd
rem hand a partial manifest to UnrealPak.
set "_WME_FAIL="
for /R "%ENGINEROOT%\Config\Windows" %%F in (*) do (
    call :WriteManifestEntry "%%~fF" "%ENGINEROOT%\Config\Windows" "../../../Engine/Config/Windows" || set "_WME_FAIL=1"
)
if defined _WME_FAIL (
    echo ERROR: One or more :WriteManifestEntry calls failed - refusing to build pak. 1>&2
    set "_WME_FAIL="
    exit /B 1
)

rem --- Create UnrealConsole.pak ---
rem Sanity-check that the manifest actually has entries before we hand it to
rem UnrealPak. If the for-loops above produced zero matches (e.g. someone
rem ships a stripped Engine/Config/ tree), UnrealPak would happily build an
rem empty pak and the resulting standalone install would silently launch
rem without engine config.
for %%S in ("%MANIFEST%") do set "_MANIFEST_SIZE=%%~zS"
if not defined _MANIFEST_SIZE set "_MANIFEST_SIZE=0"
if "%_MANIFEST_SIZE%"=="0" (
    echo ERROR: Manifest "%MANIFEST%" is empty - no Config files were
    echo        enumerated. Refusing to build an empty pak.
    exit /B 1
)
set "_MANIFEST_SIZE="
set "PAKOUT=%OUTDIR%\Engine\Programs\UnrealConsole\Content\Paks"
mkdir "%PAKOUT%" 2>nul
del "%PAKOUT%\UnrealConsole.pak" 2>nul
"%ENGINEROOT%\Binaries\Win64\UnrealPak.exe" "%PAKOUT%\UnrealConsole.pak" -Create="%MANIFEST%"
if %ERRORLEVEL% NEQ 0 (
    echo ERROR: UnrealPak failed with exit code %ERRORLEVEL%
    exit /B 1
)

del "%MANIFEST%"

echo Done.
exit /B 0

:WriteManifestEntry
rem %1=full path on disk  %2=base dir on disk  %3=UE base path
rem Strip the base prefix by length (substring-by-position) rather than via
rem %VAR:search=replace% substitution. cmd's substring substitution is
rem case-sensitive but Windows paths are not — if the casing of %~2 doesn't
rem match the casing that `for /R` produces, the prefix strip silently fails
rem and the manifest entry ends up malformed (absolute path embedded inside
rem the UE-relative field). The length-based form also sidesteps the '='/'*'
rem metacharacters that would otherwise confuse %VAR:search=replace%.
rem
rem Two nested setlocals: the outer one captures %~1/%~2/%~3 into vars with
rem delayed expansion OFF, so any literal '!' in the input path is preserved
rem as-is (otherwise `set "_full=%~1"` parsed under EnableDelayedExpansion
rem would strip / re-interpret any '!' chars in the value). The inner one
rem enables delayed expansion for the strlen math and the substring strip.
setlocal
set "_full=%~1"
set "_base=%~2"
set "_up3=%~3"
set "_mfst=%MANIFEST%"
setlocal EnableDelayedExpansion

rem Binary-search string length of _base — log2(N) iterations. The strlen
rem idiom counts the highest offset where ~N,1 is non-empty and then +1's to
rem turn (length-1) into length.
set "_tmp=!_base!"
set "_blen=0"
for %%N in (4096 2048 1024 512 256 128 64 32 16 8 4 2 1) do (
    if not "!_tmp:~%%N,1!"=="" (
        set /a _blen+=%%N
        set "_tmp=!_tmp:~%%N!"
    )
)
set /a _blen+=1
rem Add one more for the path separator that follows the base dir; the result
rem is the count of leading chars to strip from _full to get the relative part.
set /a _striplen=_blen+1

rem Sanity-check that _full really starts with "_base\" (case-insensitive),
rem so a path that's not under the base dir produces a visible error instead
rem of a silently-wrong manifest entry.
set "_prefix=!_full:~0,%_striplen%!"
if /I not "!_prefix!"=="!_base!\" (
    echo ERROR: "!_full!" is not under "!_base!" 1>&2
    endlocal
    endlocal
    exit /B 1
)

set "_rel=!_full:~%_striplen%!"
set "_rel=!_rel:\=/!"
>> "!_mfst!" echo "!_full!" "!_up3!/!_rel!"
endlocal
endlocal
goto :eof

:RequireFile
rem %1 = path that must exist as a file. Sets _PREFLIGHT_FAIL=1 on miss.
if not exist "%~1" (
    echo ERROR: Required file not found: "%~1" 1>&2
    set "_PREFLIGHT_FAIL=1"
)
goto :eof

:RequireDir
rem %1 = path that must exist as a directory. Sets _PREFLIGHT_FAIL=1 on miss.
if not exist "%~1\" (
    echo ERROR: Required directory not found: "%~1" 1>&2
    set "_PREFLIGHT_FAIL=1"
)
goto :eof
