REM Copyright Epic Games, Inc. All Rights Reserved.
REM Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

if not "%UE_SDKS_ROOT%"=="" (for /F "tokens=*" %%A in (%UE_SDKS_ROOT%\HostWin64\Android\OutputEnvVars.txt) do set %%A)