@rem Copyright Epic Games, Inc. All Rights Reserved.
@rem Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
@echo off

rem Builds libScudoMemoryTrace.so for Android (arm64-v8a, x86_64) via RunUAT BuildCMakeLib,
rem using the UE Android toolchain (Android-ARM64.cmake / Android-x64.cmake).

setlocal

set LIBVERSION=1.0

if "%ANDROID_NDK_ROOT%"=="" set ANDROID_NDK_ROOT=%NDK_ROOT%
if "%ANDROID_NDK_ROOT%"=="" (
	echo ERROR: Neither ANDROID_NDK_ROOT nor NDK_ROOT is set.
	exit /b 1
)
echo Using Android NDK: %ANDROID_NDK_ROOT%

set SCRIPT_DIR=%~dp0
set ENGINE_ROOT=%SCRIPT_DIR%..\..\..\..
set UAT="%ENGINE_ROOT%\Build\BatchFiles\RunUAT.bat"

rem TargetArchitecture must match the toolchain file name Android-<arch>.cmake (ARM64 / x64).
call %UAT% BuildCMakeLib -TargetPlatform=Android -TargetArchitecture=ARM64 -TargetLib=ScudoMemoryTrace -TargetLibVersion=%LIBVERSION% -TargetRootDir="%SCRIPT_DIR%." -TargetLibSourcePath="%SCRIPT_DIR%." -TargetConfigs=Release -CMakeGenerator=Makefile -MakeTarget=ScudoMemoryTrace -SkipCreateChangelist || exit /b
call %UAT% BuildCMakeLib -TargetPlatform=Android -TargetArchitecture=x64   -TargetLib=ScudoMemoryTrace -TargetLibVersion=%LIBVERSION% -TargetRootDir="%SCRIPT_DIR%." -TargetLibSourcePath="%SCRIPT_DIR%." -TargetConfigs=Release -CMakeGenerator=Makefile -MakeTarget=ScudoMemoryTrace -SkipCreateChangelist || exit /b

rem Deploy into the subdirs the packager (CopyScudoMemoryTracerLib) reads from.
if not exist "%SCRIPT_DIR%arm64-v8a" mkdir "%SCRIPT_DIR%arm64-v8a"
if not exist "%SCRIPT_DIR%x86_64"    mkdir "%SCRIPT_DIR%x86_64"
copy /y "%SCRIPT_DIR%Binaries\Android\ARM64\Release\libScudoMemoryTrace.so" "%SCRIPT_DIR%arm64-v8a\libScudoMemoryTrace.so" || exit /b
copy /y "%SCRIPT_DIR%Binaries\Android\x64\Release\libScudoMemoryTrace.so"   "%SCRIPT_DIR%x86_64\libScudoMemoryTrace.so"    || exit /b

echo.
echo Build complete. libScudoMemoryTrace.so deployed to arm64-v8a\ and x86_64\.

endlocal
