// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::UAF::UncookedOnly
{
// Version for UAF's exported AssetRegistry data. Stamped as a hidden tag on export, read back via
// FUtils::GetAssetRegistryDataVersion to tell whether cached AR data can be trusted or the asset must be reloaded.
struct FUAFAssetRegistryDataVersion
{
	enum Type
	{
		BeforeCustomVersionWasAdded = 0,

		// First versioned export of the pre-existing reference format.
		InitialVersionedExports,

		// Reference exports use ReferencePath and now include bindable-binding references.
		VariableReferenceExportsIncludeBindables,

		// Variable declaration exports carry the Input scope flag.
		VariableDeclarationExportsIncludeScope,

		// Declarations may carry Output scope.
		VariableDeclarationExportsIncludeOutput,

		// Reference exports include write-binding references.
		VariableReferenceExportsIncludeOutputBindings,

		// Declarations from native shared variables structs name their struct.
		VariableDeclarationExportsIncludeOwnerStruct,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};
};
}
