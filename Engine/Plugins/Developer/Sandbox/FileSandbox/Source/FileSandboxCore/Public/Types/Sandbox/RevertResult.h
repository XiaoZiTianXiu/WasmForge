// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "UObject/NameTypes.h"

namespace UE::FileSandboxCore
{
enum class ERevertErrorCode : uint8
{
	/** Revert operation was successful. */
	Success,
	/** Generic catch-all for any errors that might have occured during deleting. */
	FailedToDelete
};

/** Result of reverting a sandbox. */
struct FRevertResult
{
	/**
	 * The package names that should be hot reloaded.
	 * You must call HotReloadPackages on them.
	 */
	TArray<FName> PackagesPendingHotReload;
	
	/**
	 * The package names that should be purged.
	 * You must call PurgePackages on them.
	 */
	TArray<FName> PackagesPendingPurge;
	
	/** 
	 * Error code for this operation. 
	 * If this is non-equal to ERevertErrorCode::Success, then PackagesPendingHotReload and PackagesPendingPurge will be empty. 
	 */
	ERevertErrorCode ErrorCode = ERevertErrorCode::Success;
};
}
