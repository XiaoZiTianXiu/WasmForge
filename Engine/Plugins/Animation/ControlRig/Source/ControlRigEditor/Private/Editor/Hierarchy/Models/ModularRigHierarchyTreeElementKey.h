// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Rigs/RigHierarchyDefines.h"
#include "Templates/TypeHash.h"
#include "UObject/NameTypes.h"

/**
 * Identifies a row in the modular rig hierarchy tree. A row is a position in the module/connector namespace, 
 * optionally narrowed to a single row of an array connector.
 */
struct FModularRigHierarchyTreeElementKey
{
	FModularRigHierarchyTreeElementKey() = default;

	explicit FModularRigHierarchyTreeElementKey(const FName& InModuleName)
		: ModulePath(InModuleName)
	{
	}

	explicit FModularRigHierarchyTreeElementKey(
		const FRigHierarchyModulePath& InModulePath,
		int32 InArrayIndex = INDEX_NONE)
		: ModulePath(InModulePath)
		, ArrayIndex(InArrayIndex)
	{
	}

	/** Returns the module, or module/connector, path this row addresses. */
	const FRigHierarchyModulePath& GetModulePath() const { return ModulePath; }

	/** Returns the display-row index this row occupies within its array connector, or INDEX_NONE when the row is not an array entry. */
	int32 GetArrayIndex() const { return ArrayIndex; }

	/** Whether this is the default key, which identifies the trailing spacer row. */
	bool IsEmpty() const { return ModulePath.IsEmpty() && ArrayIndex == INDEX_NONE; }

	bool operator==(const FModularRigHierarchyTreeElementKey& InOther) const
	{
		return ArrayIndex == InOther.ArrayIndex && ModulePath == InOther.ModulePath;
	}

	bool operator!=(const FModularRigHierarchyTreeElementKey& InOther) const
	{
		return !(*this == InOther);
	}

	friend uint32 GetTypeHash(const FModularRigHierarchyTreeElementKey& InKey)
	{
		return HashCombine(GetTypeHash(InKey.ModulePath), GetTypeHash(InKey.ArrayIndex));
	}

private:
	FRigHierarchyModulePath ModulePath;
	int32 ArrayIndex = INDEX_NONE;
};
