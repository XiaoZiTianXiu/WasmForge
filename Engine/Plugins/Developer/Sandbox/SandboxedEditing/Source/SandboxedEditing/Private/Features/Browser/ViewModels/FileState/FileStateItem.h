// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/DateTime.h"
#include "Types/SandboxFileChange.h"

namespace UE::SandboxedEditing
{
/** Represents an item displayed in IFileStateViewModel. */
struct FFileStateItem
{
	/** Path to the non-sandboxed file. */
	FString NonSandboxFile;
	
	/** The operation performed on the file. */
	FileSandboxCore::ESandboxFileChange Action;
	
	/** The time of the edit */
	FDateTime Timestamp;

	explicit FFileStateItem(FString InNonSandboxFile, FileSandboxCore::ESandboxFileChange InAction, const FDateTime& InTimestamp)
		: NonSandboxFile(MoveTemp(InNonSandboxFile))
		, Action(InAction)
		, Timestamp(InTimestamp)
	{}
	
	/** @return Whether the timestamp is valid. FileSandboxCore API returns FDateTime::MinValue for invalid timestamps. */
	bool HasValidTimestamp() const { return Timestamp != FDateTime::MinValue(); }
};
}
