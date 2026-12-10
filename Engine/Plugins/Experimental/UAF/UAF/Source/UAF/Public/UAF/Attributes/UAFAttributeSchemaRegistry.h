// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/NonNullPointer.h"

#define UE_API UAF_API

class UAbstractSkeletonSetBinding;

namespace UE::UAF
{
	// Adds a set binding to the list the functions below will walk.
	// Called by the binding when it stores its first schema.
	// Registering means a post-GC prune does not have to visit every UObject to find the few bindings that have baked anything.
	// Thread safe.
	UE_API void RegisterSchemaOwner(TNonNullPtr<const UAbstractSkeletonSetBinding> SetBinding);

	// Removes a set binding from the list, called by the binding when it discards its schemas or is destroyed.
	// Thread safe.
	UE_API void UnregisterSchemaOwner(TNonNullPtr<const UAbstractSkeletonSetBinding> SetBinding);

	// Discards the stored attribute schemas of every skeletal mesh that no longer exists, on every set binding.
	// Game thread only.
	UE_API void PruneAllAttributeSchemas();

	// Discards every stored attribute schema on every set binding, they will be rebaked on next use.
	// Game thread only.
	UE_API void ResetAllAttributeSchemas();

	// Starts pruning stored attribute schemas after each garbage collection pass.
	// Game thread only.
	UE_API void RegisterAttributeSchemaPrune();

	// Stops pruning stored attribute schemas after each garbage collection pass.
	// Game thread only.
	UE_API void UnregisterAttributeSchemaPrune();
}

#undef UE_API