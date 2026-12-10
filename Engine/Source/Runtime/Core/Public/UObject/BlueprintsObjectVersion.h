// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Misc/Guid.h"

// Custom serialization version for changes made in Dev-Blueprints stream
struct FBlueprintsObjectVersion
{
	enum Type
	{
		// Before any version changes were made
		BeforeCustomVersionWasAdded = 0,
		OverridenEventReferenceFixup,
		CleanBlueprintFunctionFlags,
		ArrayGetByRefUpgrade,
		EdGraphPinOptimized,
		AllowDeletionConformed,
		AdvancedContainerSupport,
		SCSHasComponentTemplateClass,
		ComponentTemplateClassSupport,
		ArrayGetFuncsReplacedByCustomNode,
		DisallowObjectConfigVars,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	CORE_API const static FGuid GUID;

private:
	FBlueprintsObjectVersion() {}
};
