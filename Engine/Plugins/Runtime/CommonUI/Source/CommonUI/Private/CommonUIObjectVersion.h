// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/Guid.h"

// Custom serialization version for changes made to the CommonUI module
namespace ECommonUIObjectVersion
{
	enum Type
	{
		Initial = 0,

		// Updated the UCommonUILoadGuard to expose its content in a ULoadGuardSlot
		CreatedLoadGuardSlot,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	const extern FGuid Guid;
};
