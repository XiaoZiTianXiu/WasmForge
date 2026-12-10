// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"

#include "AnimNextRigVMFunctionData.generated.h"

// Packed (direction|index) for a function's external variable: top bit = input/output, lower 31 bits = the external-variable index.
struct FArgumentIndexAndDirection
{
	FArgumentIndexAndDirection(uint32 Index, bool bIsInput)
	{
		check(Index <= 0x7FFFFFFFu);
		Value = (bIsInput ? (1u << 31) : 0u) | (Index & 0x7FFFFFFFu);
	}

	bool IsInput() const { return (Value & 0x80000000u) != 0; }
	bool IsOutput() const { return !IsInput(); }
	uint32 GetIndex() const { return Value & 0x7FFFFFFFu; }
	uint32 GetValue() const { return Value; }

	explicit FArgumentIndexAndDirection(uint32 InValue) : Value(InValue) {}
protected:
	uint32 Value;
};

// Rebuilt from scratch by UUAFRigVMAssetEditorData::BuildFunctionWrapperEvents on every compile, so internal layout changes don't require a serialization version gate.
USTRUCT()
struct FAnimNextRigVMFunctionData
{
	GENERATED_BODY()

	friend class UUAFRigVMAssetEditorData;

	// Stable GUID identifying the function (survives renames). This corresponds to the RigVM function's GUID
	UPROPERTY()
	FGuid FunctionGuid;

	// The name of the function
	UPROPERTY()
	FName Name;

	// The mangled event name of the function
	UPROPERTY()
	FName EventName;

	// Public functions are allowed for cross-vm calls, private are internal(owner)-asset only
	UPROPERTY()
	bool bIsPublic = true;

	// Unset when the function has no argument called InName.
	TOptional<FArgumentIndexAndDirection> FindArgument(FName InName) const;

	uint32 NumberOfArguments() const { return ArgumentIndexAndDirections.Num(); }

	FArgumentIndexAndDirection ArgumentIndexAndDirection(int32 Index) const { return FArgumentIndexAndDirection(ArgumentIndexAndDirections[Index]); }

	// The function's only output, or unset unless it declares exactly one.
	TOptional<FArgumentIndexAndDirection> FindSingleOutput() const;

protected:
	// Packed (direction|index) into RigVM external variables for each arg.
	// Parallel to ArgNames: ArgumentIndexAndDirections[i] is the packed value for arg i.
	UPROPERTY()
	TArray<uint32> ArgumentIndexAndDirections;

	// Argument names; parallel to ArgumentIndexAndDirections for name-based dispatch lookup.
	UPROPERTY()
	TArray<FName> ArgNames;
};

inline TOptional<FArgumentIndexAndDirection> FAnimNextRigVMFunctionData::FindArgument(FName InName) const
{
	const int32 ArgArrayIndex = ArgNames.IndexOfByKey(InName);
	if (!ArgumentIndexAndDirections.IsValidIndex(ArgArrayIndex))
	{
		return TOptional<FArgumentIndexAndDirection>();
	}
	return FArgumentIndexAndDirection(ArgumentIndexAndDirections[ArgArrayIndex]);
}

inline TOptional<FArgumentIndexAndDirection> FAnimNextRigVMFunctionData::FindSingleOutput() const
{
	TOptional<FArgumentIndexAndDirection> Found;
	for (const uint32 Value : ArgumentIndexAndDirections)
	{
		const FArgumentIndexAndDirection Argument(Value);
		if (Argument.IsOutput())
		{
			if (Found.IsSet())
			{
				return TOptional<FArgumentIndexAndDirection>();
			}
			Found = Argument;
		}
	}
	return Found;
}