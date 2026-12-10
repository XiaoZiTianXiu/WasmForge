// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

namespace UE::SandboxedEditing
{
/** Result of validating user selected files before import. */
struct FImportValidationResult
{
	/**
	 * The root paths of sandboxes that already exist and would be overwritten by the import operation. 
	 * Ask the user to confirm overwrite. 
	 */
	TArray<FString> AskForOverwrite;
	
	/** Paths to zips that the user selected but that do not contain any valid sandboxes. */
	TArray<FString> InvalidZips;
};
}