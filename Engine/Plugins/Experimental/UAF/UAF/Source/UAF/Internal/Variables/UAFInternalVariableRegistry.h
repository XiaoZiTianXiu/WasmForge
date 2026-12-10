// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectKey.h"

struct FUAFAssetInstance;
struct FUAFInstanceVariableContainer;

namespace UE::UAF::Tests
{
	struct FInternalVariableRegistryTestFixture;
}

namespace UE::UAF
{

// One shared Internal/Local variable container per referenced variable source per
// module instance. Any instance in the module referencing the same source (asset,
// native struct, or RigVM-interface asset) shares one container, siblings included.
//
// Lifetime: the registry map holds weak refs only; referencing instances co-own the
// containers. A container lives as long as any referencing instance and resets to
// defaults on re-creation.
//
// Lives on FAnimNextModuleInstance: Internal variables are per-system-instance state
// and must not survive system swaps (unlike Input variables, whose storage lives in
// the root FUAFInputVariableContext).
//
// Threading: no locking. This registry is owned by a single FAnimNextModuleInstance and
// is only ever touched by that system's own work. All access is via
// GetRootInstance()->GetInternalVariableRegistry(), never cross-system or external. A UAF
// system evaluates on one thread at a time; systems do not fan out to multiple workers.
// A different system may run in parallel, but it has its own instance and registry. The
// schedule fences the system's game-thread work (Initialize/Reset/teardown) from its
// worker-thread evaluation. No two threads ever touch a given registry concurrently.
struct FUAFInternalVariableRegistry
{
	// Gets or lazily creates the shared container for the given source. Called during instance
	// initialization: the root initializes on the game thread; child instances initialize on
	// the owning system's evaluation thread. Overridden containers must not go through the
	// registry - overrides are per-instance state and are created instance-owned by the caller.
	UAF_API TSharedRef<FUAFInstanceVariableContainer> GetOrCreateContainer(const UObject* InSource, const FUAFAssetInstance& InFirstReferencingInstance);

	// Finds the live shared container for a source, if any referencing instance keeps it alive.
	// Does not create. Called during variable resolution on the owning system's evaluation thread.
	UAF_API TSharedPtr<FUAFInstanceVariableContainer> FindContainer(const UObject* InSource);

private:
	friend struct UE::UAF::Tests::FInternalVariableRegistryTestFixture;

	TMap<TObjectKey<const UObject>, TWeakPtr<FUAFInstanceVariableContainer>> Containers;
};

} // namespace UE::UAF
