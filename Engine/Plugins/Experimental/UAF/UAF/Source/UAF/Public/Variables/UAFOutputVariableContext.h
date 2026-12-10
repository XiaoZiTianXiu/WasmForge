// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/TransactionallySafeSharedMutex.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/SharedPointer.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectKey.h"
#include "Variables/AnimNextVariableReference.h"

class UUAFRigVMAsset;
struct FAnimNextParamType;

namespace UE::UAF
{

struct FUAFOutputVariableContext;

// Live storage shared by all registrations of one Output provider in this System.
struct FUAFOutputVariableProviderEntry
{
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
	friend FUAFOutputVariableContext;

	TObjectPtr<const UUAFRigVMAsset> ProviderAsset;
	// Release finds the entry by this key; the collector may clear ProviderAsset first.
	TObjectKey<const UUAFRigVMAsset> ProviderKey;
	FInstancedPropertyBag LiveValues;
	TMap<FName, int32> NameToIndex;
};

// Refcounted registration token. Releasing the last token removes the live entry;
// the last publication remains readable until the next Publish.
struct FUAFOutputVariableProviderHandle
{
	UAF_API ~FUAFOutputVariableProviderHandle();

	FUAFOutputVariableProviderHandle(const FUAFOutputVariableProviderHandle&) = delete;
	FUAFOutputVariableProviderHandle& operator=(const FUAFOutputVariableProviderHandle&) = delete;

	// For evaluation-side RigVM binding. Recompilation invalidates the returned pointer.
	UAF_API uint8* GetLiveVariableMemory(FName InVariableName) const;

private:
	friend FUAFOutputVariableContext;

	FUAFOutputVariableProviderHandle() = default;

	TWeakPtr<FUAFOutputVariableContext> OwningContext;
	TSharedPtr<FUAFOutputVariableProviderEntry> Entry;
};

// Per-System animation-authored state. Live access, registration and publication
// belong to the System's serialized execution work, never to external readers.
// ReadVariable reads a separately published snapshot and can run concurrently with
// evaluation. Its callback must not re-enter this context or retain the view.
//
// Property values are copied, not the object graph behind UObject/shared pointers.
// Referenced objects retain their own thread-safety and lifetime contracts.
struct FUAFOutputVariableContext : public FGCObject, public TSharedFromThis<FUAFOutputVariableContext>
{
	[[nodiscard]] static UAF_API TSharedRef<FUAFOutputVariableContext> Create();

	// Each registration returns a new token sharing the provider's live entry.
	// Returns null for a provider without Output variables.
	[[nodiscard]] UAF_API TSharedPtr<FUAFOutputVariableProviderHandle> RegisterVariables(const UUAFRigVMAsset* InProvider);

	// Live, evaluation-side operations. References must identify their provider.
	UAF_API EPropertyBagResult ReadLiveVariable(
		const FAnimNextVariableReference& InVariable,
		const FAnimNextParamType& InType,
		TArrayView<uint8> OutValue,
		const FProperty* InDestProperty = nullptr) const;
	UAF_API EPropertyBagResult SetVariable(
		const FAnimNextVariableReference& InVariable,
		const FAnimNextParamType& InType,
		TConstArrayView<uint8> InValue);
	UAF_API EPropertyBagResult AccessVariableProperty(
		const FAnimNextVariableReference& InVariable,
		TFunctionRef<void(const FProperty*, TArrayView<uint8>)> InFunction);

	// External, read-only access to the last publication.
	// Returns PropertyNotFound until this context publishes the provider.
	UAF_API EPropertyBagResult ReadVariable(
		const FAnimNextVariableReference& InVariable,
		const FAnimNextParamType& InType,
		TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const;

	// Publishes all providers as one generation, including direct RigVM memory writes.
	// The staging copy happens outside the publication lock. Only the final swap
	// excludes readers; evaluation never writes the currently published bags.
	UAF_API void Publish();

	UAF_API virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	UAF_API virtual FString GetReferencerName() const override;

private:
	friend FUAFOutputVariableProviderHandle;

	struct FEntryRecord
	{
		TSharedPtr<FUAFOutputVariableProviderEntry> Entry;
		int32 HandleCount = 0;
	};

	struct FSnapshot
	{
		TObjectPtr<const UUAFRigVMAsset> Provider;
		FInstancedPropertyBag Values;
	};

	FUAFOutputVariableContext() = default;

	FEntryRecord* FindOrCreateEntryRecord(const UUAFRigVMAsset* InProvider);
	void ReconcileEntryLayout(FUAFOutputVariableProviderEntry& InEntry);
	void HandleReleased(const TSharedPtr<FUAFOutputVariableProviderEntry>& InEntry);
	const FInstancedPropertyBag* FindLiveValues(const FAnimNextVariableReference& InVariable) const;

	TMap<TObjectKey<const UUAFRigVMAsset>, FEntryRecord> Entries;
	TMap<TObjectKey<const UUAFRigVMAsset>, FSnapshot> Published;
	TMap<TObjectKey<const UUAFRigVMAsset>, FSnapshot> Staging;
	mutable FTransactionallySafeSharedMutex PublicationLock;
};

} // namespace UE::UAF
