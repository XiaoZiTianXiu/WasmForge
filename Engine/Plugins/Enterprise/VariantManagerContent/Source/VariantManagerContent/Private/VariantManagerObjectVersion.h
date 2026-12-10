// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Misc/Guid.h"

// Custom serialization version for changes to variant manager objects
struct FVariantManagerObjectVersion
{
	enum Type
	{
		// Roughly corresponds to 4.21
		BeforeCustomVersionWasAdded = 0,

		CorrectSerializationOfFNameBytes,

		CategoryFlagsAndManualDisplayText,

		CorrectSerializationOfFStringBytes,

		SerializePropertiesAsNames,

		StoreDisplayOrder,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	const static FGuid GUID;

private:
	FVariantManagerObjectVersion() {}
};
