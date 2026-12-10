// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/Guid.h"
#include "UObject/SoftObjectPath.h"

/**
 * Resolves save-time TLazyObjectPtr GUIDs to FSoftObjectPath using a precomputed
 * mapping produced by the LazyObjectGuidMapCommandlet. 
 * This lets PostLoad/PostSerialize migrate persistent data from TLazyObjectPtr 
 * to TSoftObjectPtr without requiring the referenced object to be loaded.
 */
struct FLazyObjectPathResolver
{
	/** Loads <Project>/Config/LazyObjectGuidMap.ini if present. */
	static COREUOBJECT_API bool Initialize();

	/** Returns true if a mapping exists for InGuid; OutPath set to the mapped path. Logs a warning
	 *  when a valid GUID cannot be resolved (no mapping installed, or GUID absent from the mapping). */
	static COREUOBJECT_API bool TryResolve(const FGuid& InGuid, FSoftObjectPath& OutPath);

private:
	FLazyObjectPathResolver() = delete;
};
