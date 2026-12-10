// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StormSyncCoreSettings.h"

UStormSyncCoreSettings::UStormSyncCoreSettings()
{
	CategoryName = TEXT("Storm Sync");

	IgnoredPackagesInternal.Add(TEXT("/Engine"));
	IgnoredPackagesInternal.Add(TEXT("/Script"));
	ExportDefaultNameFormatString = TEXT("%Y_%m_%d_%H%M%S");
}
