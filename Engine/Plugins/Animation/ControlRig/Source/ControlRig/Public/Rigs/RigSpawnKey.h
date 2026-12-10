// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Templates/TypeHash.h"
#include "UObject/NameTypes.h"

#include "RigSpawnKey.generated.h"

/**
 * The instructions which lead to a spawn: the construction entry, then the invoke site of each
 * callable entered, then the spawning instruction.
 *
 * Two spawns of one node in two places differ by their call path, which is what tells the elements
 * they produced apart. Holds only for the byte code it was read from, since recompiling renumbers
 * instructions.
 */
USTRUCT()
struct FRigSpawnCallPath
{
	GENERATED_BODY()

	FRigSpawnCallPath() = default;

	/** InInstructions runs from the construction entry to the spawning instruction. */
	explicit FRigSpawnCallPath(const TConstArrayView<int32> InInstructions)
		: Instructions(InInstructions.GetData(), InInstructions.Num())
	{
	}

	bool IsEmpty() const { return Instructions.IsEmpty(); }

	bool operator==(const FRigSpawnCallPath& InOther) const
	{
		return Instructions == InOther.Instructions;
	}

	friend uint32 GetTypeHash(const FRigSpawnCallPath& InCallPath)
	{
		return GetArrayHash(InCallPath.Instructions.GetData(), InCallPath.Instructions.Num());
	}

private:
	UPROPERTY()
	TArray<int32> Instructions;
};

/**
 * Names one spawn of a construction run: the module which spawned, none where the rig spawned for
 * itself, and the instructions which led to the spawn.
 *
 * Two call sites of one spawn node share an instruction index but not a call path, so this is what
 * tells the elements they produced apart.
 */
struct FRigSpawnKey
{
	FName ModuleName = NAME_None;
	FRigSpawnCallPath CallPath;

	bool operator==(const FRigSpawnKey& InOther) const
	{
		return ModuleName == InOther.ModuleName && CallPath == InOther.CallPath;
	}

	friend uint32 GetTypeHash(const FRigSpawnKey& InKey)
	{
		return HashCombine(GetTypeHash(InKey.ModuleName), GetTypeHash(InKey.CallPath));
	}
};
