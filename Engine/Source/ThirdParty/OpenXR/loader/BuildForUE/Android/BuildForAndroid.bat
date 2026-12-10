@rem Copyright Epic Games, Inc. All Rights Reserved.
@echo off

rem Builds the OpenXR loader (libopenxr_loader.so) for Android
rem Unzip the OpenXR-SDK release into BuildForUE\OpenXR-SDK-release-%VERSION%\OpenXR-SDK-release-%VERSION% first.

setlocal

set VERSION=1.1.57

if "%ANDROID_NDK_ROOT%"=="" set ANDROID_NDK_ROOT=%NDK_ROOT%
if "%ANDROID_NDK_ROOT%"=="" (
	echo ERROR: Neither ANDROID_NDK_ROOT nor NDK_ROOT is set.
	exit /b 1
)
echo Using Android NDK: %ANDROID_NDK_ROOT%

set STRIP=%ANDROID_NDK_ROOT%\toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-strip.exe
if not exist "%STRIP%" (
	echo WARNING: llvm-strip not found - built libraries will NOT be stripped.
	set STRIP=
)

set ENGINE_ROOT=%~dp0..\..\..\..\..\..
set THIRDPARTY_ROOT=%ENGINE_ROOT%\Source\ThirdParty
set LOADER_ROOT=%THIRDPARTY_ROOT%\OpenXR\loader
set TARGET_LIB_SOURCE_PATH=%LOADER_ROOT%\BuildForUE\OpenXR-SDK-release-%VERSION%\OpenXR-SDK-release-%VERSION%\

if not exist "%TARGET_LIB_SOURCE_PATH%\CMakeLists.txt" (
	echo ERROR: OpenXR-SDK source not found at:
	echo   %TARGET_LIB_SOURCE_PATH%
	exit /b 1
)

set CMAKE_COMMON_ARGUMENTS=-DBUILD_TESTS=OFF -DBUILD_CONFORMANCE_TESTS=OFF -DBUILD_WITH_XLIB_HEADERS=OFF -DBUILD_WITH_XCB_HEADERS=OFF -DBUILD_WITH_WAYLAND_HEADERS=OFF -DDYNAMIC_LOADER=ON

rem arm64-v8a
call "%ENGINE_ROOT%\Build\BatchFiles\RunUAT.bat" BuildCMakeLib -TargetPlatform=Android -TargetArchitecture=ARM64 -TargetLib=openxr_loader -TargetLibVersion=%VERSION% -TargetConfigs=Release -TargetLibSourcePath=%TARGET_LIB_SOURCE_PATH% -LibOutputPath=lib -CMakeGenerator=Makefile -MakeTarget=openxr_loader -CMakeAdditionalArguments="%CMAKE_COMMON_ARGUMENTS%" -SkipCreateChangelist || exit /b

rem x86_64
call "%ENGINE_ROOT%\Build\BatchFiles\RunUAT.bat" BuildCMakeLib -TargetPlatform=Android -TargetArchitecture=x64 -TargetLib=openxr_loader -TargetLibVersion=%VERSION% -TargetConfigs=Release -TargetLibSourcePath=%TARGET_LIB_SOURCE_PATH% -LibOutputPath=lib -CMakeGenerator=Makefile -MakeTarget=openxr_loader -CMakeAdditionalArguments="%CMAKE_COMMON_ARGUMENTS%" -SkipCreateChangelist || exit /b

rem --strip-debug matches Epic's shipped loaders (drops debug info, keeps .symtab); alignment preserved.
if defined STRIP (
	echo.
	echo Stripping built libopenxr_loader.so ...
	for /r "%THIRDPARTY_ROOT%\openxr_loader\%VERSION%" %%F in (*openxr_loader.so) do (
		echo   strip %%F
		"%STRIP%" --strip-debug "%%F" || echo     WARNING: strip failed for %%F
	)
)

echo.
echo Build complete. Copy the stripped libopenxr_loader.so over the shipped prebuilts (p4 edit first):
echo   %ENGINE_ROOT%\Binaries\ThirdParty\OpenXR\Android\arm64-v8a\libopenxr_loader.so
echo   %ENGINE_ROOT%\Binaries\ThirdParty\OpenXR\Android\x86_64\libopenxr_loader.so

endlocal
