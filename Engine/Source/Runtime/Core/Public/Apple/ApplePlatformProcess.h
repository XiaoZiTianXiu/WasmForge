// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/GenericPlatformProcess.h"

/**
 * Apple common  implementation of the Process OS functions
 **/
struct CORE_API FApplePlatformProcess : public FGenericPlatformProcess
{
	static const TCHAR* UserDir();
	static const TCHAR* UserTempDir();
	static const TCHAR* UserSettingsDir();
	static const TCHAR* ApplicationSettingsDir();
	static FString GetApplicationSettingsDir(const ApplicationSettingsContext& Settings);

	// Apple specific
	static const TCHAR* UserHomeDir();
};
