@echo off
setlocal enabledelayedexpansion
chcp 65001 >nul

rem ============================================================================
rem WasmForge — Windows Chromium / Edge / Domestic Browser WebGPU Launcher
rem ============================================================================
rem Usage:
rem   launch_chromium_windows_domestic.bat <URL> [--vulkan] [--gl] [--compat-mode] [--ignore-blocklist]
rem
rem Notes:
rem   - Scans Windows PCI display adapters for domestic GPUs (Moore Threads 1ED5,
rem     Jingjia Micro 0731, Glenfly 6766, Zhaoxin 1D17, Innosilicon 1FDE/1F66/1F0A,
rem     Huawei Maleoon 19E5, Loongson 0014) and warns on hybrid GPU laptops.
rem   - Pass --vulkan if D3D12 falls back to FXC (~6x slower shader compile).
rem   - Pass --compat-mode or --gl for OpenGL ES / D3D11 Compatibility Mode fallback.
rem ============================================================================

set "TARGET_URL=%~1"
if "%TARGET_URL%"=="" set "TARGET_URL=http://127.0.0.1:8080/?compat=1"

set "USE_VULKAN=0"
set "USE_GL=0"
set "COMPAT_MODE=0"
set "IGNORE_BLOCKLIST=0"
shift
:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="--vulkan" set "USE_VULKAN=1"
if /I "%~1"=="--gl" set "USE_GL=1"
if /I "%~1"=="--compat-mode" set "COMPAT_MODE=1"
if /I "%~1"=="--ignore-blocklist" set "IGNORE_BLOCKLIST=1"
shift
goto :parse_args
:args_done

echo [WasmForge] Inspecting Windows display adapters (PCI Vendor IDs)...
powershell -NoProfile -Command ^
  "$devs = Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue; " ^
  "if ($devs) { foreach ($d in $devs) { " ^
  "  $vid = if ($d.PNPDeviceID -match 'VEN_([0-9A-Fa-f]{4})') { $Matches[1].ToUpper() } else { '????' }; " ^
  "  $tag = switch ($vid) { '1ED5' {' [Moore Threads]'} '0731' {' [Jingjia Micro]'} '6766' {' [Glenfly]'} '1D17' {' [Zhaoxin]'} '1FDE' {' [Innosilicon]'} '1F66' {' [Innosilicon]'} '1F0A' {' [Innosilicon]'} '19E5' {' [Huawei Maleoon]'} '0014' {' [Loongson]'} '1F6C' {' [MetaX]'} '1E3E' {' [Iluvatar]'} default {''} }; " ^
  "  Write-Host ('  - ' + $d.Name + ' (VEN_' + $vid + ')' + $tag) " ^
  "}; if (($devs | Measure-Object).Count -gt 1) { Write-Host '[WasmForge] Tip: Multiple GPUs detected. Set browser to High Performance in Windows Settings -> Display -> Graphics.' } }"

set "BROWSER="
for %%P in (
    "%ProgramFiles%\Google\Chrome\Application\chrome.exe"
    "%ProgramFiles(x86)%\Google\Chrome\Application\chrome.exe"
    "%LocalAppData%\Google\Chrome\Application\chrome.exe"
    "%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe"
    "%ProgramFiles%\Microsoft\Edge\Application\msedge.exe"
    "%LocalAppData%\360Chrome\Chrome\Application\360chrome.exe"
    "%ProgramFiles(x86)%\QAXBrowser\Application\qaxbrowser.exe"
) do (
    if exist %%~P (
        set "BROWSER=%%~P"
        goto :found_browser
    )
)

:found_browser
if "%BROWSER%"=="" (
    echo [WasmForge] Could not find Chrome, Edge, 360Chrome, or QAXBrowser automatically.
    exit /b 1
)

set "FLAGS=--enable-unsafe-webgpu --enable-gpu-rasterization --enable-zero-copy"
if "%USE_VULKAN%"=="1" (
    set "FLAGS=%FLAGS% --enable-features=Vulkan --use-angle=vulkan"
) else if "%USE_GL%"=="1" (
    set "FLAGS=%FLAGS% --use-angle=gl"
) else if "%COMPAT_MODE%"=="1" (
    set "FLAGS=%FLAGS% --use-angle=d3d11"
)
if "%IGNORE_BLOCKLIST%"=="1" (
    set "FLAGS=%FLAGS% --ignore-gpu-blocklist"
)

if "%COMPAT_MODE%"=="1" (
    echo %TARGET_URL% | findstr /C:"compat-mode=" >nul
    if errorlevel 1 (
        echo %TARGET_URL% | findstr /C:"?" >nul
        if errorlevel 1 (set "TARGET_URL=%TARGET_URL%?compat-mode=1") else (set "TARGET_URL=%TARGET_URL%&compat-mode=1")
    )
)

echo [WasmForge] Browser : %BROWSER%
echo [WasmForge] Flags   : %FLAGS%
echo [WasmForge] URL     : %TARGET_URL%
start "" "%BROWSER%" %FLAGS% "%TARGET_URL%"
endlocal
