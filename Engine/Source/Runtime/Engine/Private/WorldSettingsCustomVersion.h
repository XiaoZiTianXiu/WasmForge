// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Guid.h"

// Custom serialization version for all packages containing WorldSetting
struct FWorldSettingCustomVersion
{
	enum Type
	{
		// Before any version changes were made
		BeforeCustomVersionWasAdded = 0,

		// Deprecated bEnableHierarchicalLODSystem
		DeprecatedEnableHierarchicalLODSystem = 1,

		// DO NOT ADD NEW VERSIONS. THIS SHOULD NOT BE USED
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	const static FGuid GUID;

	FWorldSettingCustomVersion() = delete;
};
