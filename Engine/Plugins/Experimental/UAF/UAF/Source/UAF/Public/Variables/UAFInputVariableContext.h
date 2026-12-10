// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Async/TransactionallySafeSharedMutex.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectKey.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFVariableOverridesDefs.h"

struct FAnimNextParamType;

namespace UE::UAF
{

struct FUAFInputVariableContext;

// Live storage for one registered Input provider: an asset (UUAFSharedVariables or
// UUAFSystem) or an Input native struct (FUAFNativeInputVariablesBase). Holds only the
// provider's Input variables, instantiated from its Input defaults; the provider's
// Internal/Local variables live with the asset instance chain instead.
// FIXME: an Input native struct is stored as property bags mirroring its members; storing
// struct instances instead would skip the bag layout and per-member defaults.
struct FUAFInputVariableProviderEntry
{
	// Stable pointer to a variable's live storage, valid while the entry is alive; binds RigVM
	// external Get reads directly to the shared input storage (no copy). Only ever read inside
	// UAF (Set is forbidden on Input), so exposing it mutably is safe. Null if not this provider.
	uint8* GetLiveVariableMemory(FName InVariableName)
	{
		const int32* Index = NameToIndex.Find(InVariableName);
		if (Index == nullptr)
		{
			return nullptr;
		}
		const FPropertyBagPropertyDesc& Desc = LiveValues.GetPropertyBagStruct()->GetPropertyDescs()[*Index];
		return Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(LiveValues.GetMutableValue().GetMemory());
	}

private:
	friend FUAFInputVariableContext;

	TObjectPtr<const UObject> Provider;

	FInstancedPropertyBag LiveValues;

	// Double-buffered pending external writes. External writers target
	// WriteBuffers[WriteIndex]; FlushDirtyInputs flips the index and copies the dirty
	// values of the flipped-out buffer into LiveValues.
	FInstancedPropertyBag WriteBuffers[2];

	// Per-variable dirty flags, one set per write buffer
	TBitArray<> DirtyFlags[2];

	// Whether any variable is dirty, one flag per write buffer
	bool bAnyDirty[2] = { false, false };

	// The write buffer external writers currently target. Guarded by the context lock.
	int32 WriteIndex = 0;

	// Variable name to property index; all three bags share the same layout
	TMap<FName, int32> NameToIndex;
};

// Refcounted registration token for an Input provider. Dropping the last handle for a
// provider tears its entry down. Entries created lazily by an external write have no
// handles and live until the context is destroyed.
struct FUAFInputVariableProviderHandle
{
	UAF_API ~FUAFInputVariableProviderHandle();

	FUAFInputVariableProviderHandle(const FUAFInputVariableProviderHandle&) = delete;
	FUAFInputVariableProviderHandle& operator=(const FUAFInputVariableProviderHandle&) = delete;

	// Stable pointer to a registered Input variable's live storage, valid for this handle's
	// lifetime. For UAF-internal RigVM external-variable binding (Get nodes). Null if the
	// variable is not part of the provider.
	UAF_API uint8* GetLiveVariableMemory(FName InVariableName) const;

private:
	friend FUAFInputVariableContext;

	FUAFInputVariableProviderHandle() = default;

	TWeakPtr<FUAFInputVariableContext> OwningContext;
	TSharedPtr<FUAFInputVariableProviderEntry> Entry;
};

// Root-owned registry of all live Input variable storage.
//
// The context is the Input domain only: callers outside UAF read and write variables
// through it. It is also the last step of UAF-internal resolution. It is owned one
// level above the running system (the UUAFComponent on actors) so that
// SharedVars-provided Inputs survive system swaps. Internal/Local variables never
// live here - their lifetime is tied to the asset instance chain.
//
// Threading contract:
// - Registration, external Set/Read and handle release are game-thread operations.
// - FlushDirtyInputs is called once per tick from the consuming module's bindings
//   event, before evaluation reads LiveValues. One consuming module per context.
// - A consuming entry holds a provider registration handle for its lifetime. The
//   entry's storage cannot be torn down while that consumer may still read it.
struct FUAFInputVariableContext : public FGCObject, public TSharedFromThis<FUAFInputVariableContext>
{
	// Contexts are always shared-owned so provider handles can weakly reference them
	[[nodiscard]] static UAF_API TSharedRef<FUAFInputVariableContext> Create();

	UAF_API virtual ~FUAFInputVariableContext() override;

	// Get a provider's Input defaults: an asset's compiled Input bag or an Input native
	// struct's members. Null if the object cannot provide Input variables.
	static UAF_API const FInstancedPropertyBag* GetProviderInputDefaults(const UObject* InProvider);

	// Registers (or joins) the Input provider entry for the given asset or native struct.
	// Re-registering an already-registered provider returns a new handle to the same live
	// entry. Values written by external code persist across system swaps while any handle
	// (or the swap overlap) keeps the entry alive.
	[[nodiscard]] UAF_API TSharedPtr<FUAFInputVariableProviderHandle> RegisterVariables(const UObject* InProvider);

	// Sets an Input variable's pending value; evaluation sees it after the next flush.
	// The reference must carry the provider. Compatible value types convert on
	// write. A missing entry is created lazily and rooted for the context's lifetime
	// if the compiled Input bag declares the variable.
	UAF_API EPropertyBagResult SetVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue);

	// Writes an Input variable's pending value in place via callback (copy-free for
	// large values). Same lazy-creation and visibility semantics as SetVariable.
	// Types must match exactly; no conversions are performed.
	UAF_API EPropertyBagResult WriteVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction);

	// Reads an Input variable via callback over the value memory: the pending written
	// value if one is queued, otherwise the live value, otherwise the provider's
	// default. Compatible value types convert on read.
	UAF_API EPropertyBagResult ReadVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const;

	// Finds the registered provider declaring the given Input variable name, or null.
	// Supports name-only references (the deprecated component Set Variable path);
	// with several declaring providers the first registered one wins.
	UAF_API const UObject* FindProviderByName(FName InVariableName) const;

	// Reads an Input variable's live (flushed) value, or the provider's default
	// when no entry exists. For UAF-internal readers: pending external writes are not
	// visible until the next flush, keeping values stable within an evaluation.
	// Compatible value types convert on read.
	UAF_API EPropertyBagResult ReadLiveVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutValue, const FProperty* InDestProperty = nullptr) const;

	// Flips the write buffers and copies pending external writes into the live values.
	// Called once per tick by the consuming module before evaluation reads.
	UAF_API void FlushDirtyInputs();

#if UAF_VARIABLE_OVERRIDES_ENABLED
	// Writes straight into an Input variable's live (already flushed) storage, so the value is visible to the evaluation currently in progress rather than the next one.
	// Debug tooling only - backs variable overrides, re-applied every tick from the top of Run Anim
	UAF_API EPropertyBagResult DebugOverrideVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue);

	// Enumerates the Input variables of every registered provider, paired with the asset that declares them.
	// Input variables live here rather than in the instance's variable containers, so this is the only way debug tooling can resolve one by name.
	UAF_API void DebugForEachVariable(TFunctionRef<void(const FAnimNextVariableReference&, const FAnimNextParamType&)> InFunction) const;
#endif

	// FGCObject interface
	UAF_API virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	UAF_API virtual FString GetReferencerName() const override;

private:
	friend FUAFInputVariableProviderHandle;

	FUAFInputVariableContext() = default;

	struct FEntryRecord
	{
		TSharedPtr<FUAFInputVariableProviderEntry> Entry;

		// Number of live handles referencing the entry
		int32 HandleCount = 0;

		// True when the entry was created lazily by an external write; such entries
		// have no handles and live until the context is destroyed
		bool bContextOwned = false;
	};

	// Creates (or finds) the entry record for a provider. Caller holds the write lock.
	// An entry with a stale layout (editor recompile) is reconciled first.
	FEntryRecord* FindOrCreateEntryRecord(const UObject* InProvider, const FInstancedPropertyBag& InInputDefaults, bool bContextOwned);

	// Adopts a recompiled Input layout on a surviving entry, preserving migrating
	// values. Caller holds the write lock.
	static void ReconcileEntryLayout(FUAFInputVariableProviderEntry& Entry);

	// Called by handle destruction; removes the entry when the last handle drops
	void HandleReleased(const TSharedPtr<FUAFInputVariableProviderEntry>& InEntry);

	TMap<TObjectKey<const UObject>, FEntryRecord> Entries;

	// Transactionally safe so external writes are valid inside AutoRTFM (Verse) transactions
	mutable FTransactionallySafeSharedMutex Lock;
};

} // namespace UE::UAF
