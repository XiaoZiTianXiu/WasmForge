rem Copyright Epic Games, Inc. All Rights Reserved.
rem Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

setlocal 

pushd "%~dp0.."

rmdir /s /q bin
rmdir /s /q obj

rem Compile with defualt WithRestricted value, which may be true
dotnet publish P4VUtils.csproj /p:IsWindows=true /p:IsOSX=false /p:IsLinux=false %VERSION_ARGS%
dotnet publish P4VUtils.csproj /p:IsWindows=false /p:IsOSX=true /p:IsLinux=false %VERSION_ARGS%
dotnet publish P4VUtils.csproj /p:IsWindows=false /p:IsOSX=false /p:IsLinux=true %VERSION_ARGS%

rem Now compile with WithRestricted of false, which may compile the same as above, or differently
dotnet publish P4VUtils.csproj /p:IsWindows=true /p:IsOSX=false /p:IsLinux=false /p:WithRestricted=false %VERSION_ARGS%
dotnet publish P4VUtils.csproj /p:IsWindows=false /p:IsOSX=true /p:IsLinux=false /p:WithRestricted=false %VERSION_ARGS%
dotnet publish P4VUtils.csproj /p:IsWindows=false /p:IsOSX=false /p:IsLinux=true /p:WithRestricted=false %VERSION_ARGS%
