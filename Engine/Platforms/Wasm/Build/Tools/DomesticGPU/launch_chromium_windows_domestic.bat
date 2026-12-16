@echo off
setlocal enabledelayedexpansion
chcp 65001 >nul

rem ============================================================================
rem WasmForge — Windows Chromium/Edge WebGPU Launcher for Domestic GPUs
rem ============================================================================
rem Usage:
rem   launch_chromium_windows_domestic.bat <URL> [--vulkan] [--ignore-blocklist]
rem
rem Examples:
rem   launch_chromium_windows_domestic.bat http://127.0.0.1:8080/
rem   launch_chromium_windows_domestic.bat http://127.0.0.1:8080/?compat=1 --vulkan
rem
rem Notes:
rem   - On dual-GPU Windows systems (integrated + Moore Threads / Jingjia /
rem     Glenfly / Innosilicon discrete GPU), Chrome ignores WebGPU powerPreference
rem     and follows Windows Graphics Settings. Add chrome.exe / msedge.exe in:
rem     Settings -> System -> Display -> Graphics -> High performance.
rem   - Pass --vulkan if the D3D12 driver falls back to FXC (~6x slower shader
rem     compile) or exhibits D3D12 PSO stalls on your domestic GPU driver.
rem ============================================================================

set "TARGET_URL=%~1"
if "%TARGET_URL%"=="" set "TARGET_URL=http://127.0.0.1:8080/?compat=1"

set "USE_VULKAN=0"
set "IGNORE_BLOCKLIST=0"
shift
:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="--vulkan" set "USE_VULKAN=1"
if /I "%~1"=="--ignore-blocklist" set "IGNORE_BLOCKLIST=1"
shift
goto :parse_args
:args_done

set "BROWSER="
for %%P in (
    "%ProgramFiles%\Google\Chrome\Application\chrome.exe"
    "%ProgramFiles(x86)%\Google\Chrome\Application\chrome.exe"
    "%LocalAppData%\Google\Chrome\Application\chrome.exe"
    "%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe"
    "%ProgramFiles%\Microsoft\Edge\Application\msedge.exe"
) do (
    if exist %%~P (
        set "BROWSER=%%~P"
        goto :found_browser
    )
)

:found_browser
if "%BROWSER%"=="" (
    echo [WasmForge] Could not find Chrome or Edge automatically. Set BROWSER or launch Chromium manually.
    exit /b 1
)

set "FLAGS=--enable-unsafe-webgpu --enable-gpu-rasterization --enable-zero-copy"
if "%USE_VULKAN%"=="1" (
    set "FLAGS=%FLAGS% --enable-features=Vulkan --use-angle=vulkan"
)
if "%IGNORE_BLOCKLIST%"=="1" (
    set "FLAGS=%FLAGS% --ignore-gpu-blocklist"
)

echo [WasmForge] Browser : %BROWSER%
echo [WasmForge] Flags   : %FLAGS%
echo [WasmForge] URL     : %TARGET_URL%
start "" "%BROWSER%" %FLAGS% "%TARGET_URL%"
endlocal
