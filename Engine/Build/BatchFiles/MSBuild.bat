@echo off

rem ## Unreal Engine Visual Studio MSBuild Execution Script
rem ## Copyright Epic Games, Inc. All Rights Reserved.
rem ## Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
rem ##
rem ## This script is expecting to exist in the UE4 Engine/Build/BatchFiles directory.  It will not work correctly
rem ## if you copy it to a different location and run it.

setlocal

rem ## Determine path to MSBuild
call "%~dp0GetMSBuildPath.bat"

rem ## Call MSBuild, passing in any supplied parameters
%MSBUILD_EXE% /nologo %*