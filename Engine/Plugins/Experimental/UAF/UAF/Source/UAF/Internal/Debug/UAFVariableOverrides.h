// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Variables/UAFVariableOverridesDefs.h"

#if UAF_VARIABLE_OVERRIDES_ENABLED

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/TransactionallySafeRWLock.h"
#include "Param/ParamType.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/NameTypes.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFVariableScope.h"

#define UE_API UAF_API

class FReferenceCollector;
struct FUAFAssetInstance;

namespace UE::UAF::Debug
{

// Variable value overrides 
//
// Owned by a UUAFComponent, this struct holds a set of variable values to overwrite every  frame.
// Overrides are added/written from the game thread (console commands, the Variable Watch window), and read from anim worker threads during apply.
struct FUAFVariableOverrides
{
	// Resolves InPropertyPath against the variables visible on InInstance and records the value, replacing any override already held for that variable.
	// @param    InInstance         The host's running system, used to resolve the path and type
	// @param    InPropertyPath     Variable name, optionally qualified as Asset.Variable
	// @param    InValue            The value as text, in the same form the property editor exports
	// @param    OutError           Set when the call fails, for the caller to report
	// @return true if the override was recorded
	UE_API bool SetOverride(const FUAFAssetInstance& InInstance, FStringView InPropertyPath, FStringView InValue, FString& OutError);

	// Drops the override for a variable and writes its pre-override value back.
	//
	// The restore is what makes removal actually undo anything: applying an override overwrites the
	// variable's storage, so without putting the captured value back the last value written just
	// persists for any variable the graph does not otherwise write.
	//
	// InInstance may be null during teardown, when there is no longer a system to restore into.
	// Returns false when no override matched InPropertyPath.
	UE_API bool ClearOverride(FStringView InPropertyPath, const FUAFAssetInstance* InInstance);

	// Drops every override, writing each pre-override value back. InInstance may be null.
	UE_API void ClearAllOverrides(const FUAFAssetInstance* InInstance);

	// True while nothing is overridden
	UE_API bool IsEmpty() const;

	// Writes the registered overrides belonging to InPhase to InInstance
	UE_API void ApplyOverrides(const FUAFAssetInstance& InInstance, EVariableOverrideApplyPhase InPhase) const;

	// Enumerates the current overrides as (variable, scope, value text) for reporting back to whoever set them.
	UE_API void ForEachOverride(TFunctionRef<void(const FAnimNextVariableReference&, EUAFVariableScope, const FString&)> InFunction) const;

	// GC support. The host component is responsible for calling this (override values can be objects and need to be tracked for GC)
	UE_API void AddReferencedObjects(FReferenceCollector& Collector);

private:
	struct FEntry
	{
		FAnimNextVariableReference Variable;

		FAnimNextParamType Type;

		// Declared scope, recorded at set time so apply can be split by phase
		EUAFVariableScope Scope = EUAFVariableScope::Internal;

		// This override's slot in Values PropertyBag. Distinct from the variable's own name, which can collide between two variables declared on different assets.
		FName ValueName;
	};

	// Index of the entry matching InPropertyPath, or INDEX_NONE
	int32 FindEntryIndex(FStringView InPropertyPath) const;

	// Reads the variable's current value into its Originals slot. Caller holds the write lock.
	void CaptureOriginal(const FUAFAssetInstance& InInstance, const FEntry& InEntry);

	// Writes the Originals slot back onto the variable. Caller holds the write lock.
	void RestoreOriginal(const FUAFAssetInstance& InInstance, const FEntry& InEntry) const;

	FInstancedPropertyBag Values;

	// The variable's value as it was before it was first overridden, same slot names as Values.
	// Captured once per entry, on the call that creates it, so repeated edits to a live override
	// cannot overwrite it with the override's own value.
	FInstancedPropertyBag Originals;

	TArray<FEntry> Entries;

	// Guards Values and Entries. Writes are rare and human driven; the read side runs on anim worker threads once per Run Anim Node execution.
	mutable FTransactionallySafeRWLock Lock;

	// Distinguishes value slots for identically named variables from different assets
	int32 NextValueSlotId = 0;
};

} // end namespace UE::UAF::Debug

#undef UE_API

#endif // UAF_TRACE_ENABLED
