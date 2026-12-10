// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFOutputVariableContext.h"

#include "AnimNextRigVMAsset.h"
#include "Async/SharedLock.h"
#include "Async/UniqueLock.h"
#include "Param/ParamType.h"
#include "Variables/UAFVariableTypeConversion.h"
#include "Variables/UAFVariableBagUtils.h"

namespace UE::UAF
{

namespace Private
{

static const UUAFRigVMAsset* GetOutputProvider(const FAnimNextVariableReference& InVariable)
{
	const UUAFRigVMAsset* Provider = Cast<UUAFRigVMAsset>(InVariable.GetObject());
	return Provider && Provider->GetOutputVariableDefaults().FindPropertyDescByName(InVariable.GetName()) ? Provider : nullptr;
}

static void ReconcileOutputValues(FInstancedPropertyBag& InOutValues, const FInstancedPropertyBag& InDefaults)
{
	FInstancedPropertyBag Migrated = InDefaults;
	if (const UPropertyBag* NewLayout = Migrated.GetPropertyBagStruct())
	{
		for (const FPropertyBagPropertyDesc& Desc : NewLayout->GetPropertyDescs())
		{
			const int32 OldIndex = FindVariableIndex(InOutValues, Desc.Name);
			if (OldIndex != INDEX_NONE)
			{
				const FAnimNextParamType Type = FAnimNextParamType::FromPropertyBagPropertyDesc(Desc);
				uint8* Memory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(Migrated.GetMutableValue().GetMemory());
				CopyValueFromBagSlot(InOutValues, OldIndex, Type, TArrayView<uint8>(Memory, Type.GetSize()));
			}
		}
	}
	InOutValues = MoveTemp(Migrated);
}

static void BuildOutputNameToIndex(const FInstancedPropertyBag& InValues, TMap<FName, int32>& OutNameToIndex)
{
	OutNameToIndex.Reset();
	if (const UPropertyBag* BagStruct = InValues.GetPropertyBagStruct())
	{
		TConstArrayView<FPropertyBagPropertyDesc> Descs = BagStruct->GetPropertyDescs();
		OutNameToIndex.Reserve(Descs.Num());
		for (int32 Index = 0; Index < Descs.Num(); ++Index)
		{
			OutNameToIndex.Add(Descs[Index].Name, Index);
		}
	}
}

} // namespace Private

FUAFOutputVariableProviderHandle::~FUAFOutputVariableProviderHandle()
{
	if (TSharedPtr<FUAFOutputVariableContext> Context = OwningContext.Pin())
	{
		Context->HandleReleased(Entry);
	}
}

uint8* FUAFOutputVariableProviderHandle::GetLiveVariableMemory(FName InVariableName) const
{
	return Entry.IsValid() ? Entry->GetLiveVariableMemory(InVariableName) : nullptr;
}

TSharedRef<FUAFOutputVariableContext> FUAFOutputVariableContext::Create()
{
	return MakeShareable(new FUAFOutputVariableContext());
}

void FUAFOutputVariableContext::ReconcileEntryLayout(FUAFOutputVariableProviderEntry& InEntry)
{
	const FInstancedPropertyBag& Defaults = InEntry.ProviderAsset->GetOutputVariableDefaults();
	if (InEntry.LiveValues.GetPropertyBagStruct() == Defaults.GetPropertyBagStruct())
	{
		return;
	}
	Private::ReconcileOutputValues(InEntry.LiveValues, Defaults);
	Private::BuildOutputNameToIndex(InEntry.LiveValues, InEntry.NameToIndex);

	// Migrate the publication independently so unpublished live writes cannot escape.
	FInstancedPropertyBag PreviousPublication;
	bool bHasPublication = false;
	{
		TSharedLock Lock(PublicationLock);
		if (const FSnapshot* Snapshot = Published.Find(InEntry.ProviderAsset))
		{
			PreviousPublication = Snapshot->Values;
			bHasPublication = true;
		}
	}
	if (bHasPublication)
	{
		Private::ReconcileOutputValues(PreviousPublication, Defaults);
		TUniqueLock Lock(PublicationLock);
		Published.FindChecked(InEntry.ProviderAsset).Values = MoveTemp(PreviousPublication);
	}
	Staging.Remove(InEntry.ProviderAsset);
}

FUAFOutputVariableContext::FEntryRecord* FUAFOutputVariableContext::FindOrCreateEntryRecord(const UUAFRigVMAsset* InProvider)
{
	if (FEntryRecord* Record = Entries.Find(InProvider))
	{
		ReconcileEntryLayout(*Record->Entry);
		return Record;
	}

	TSharedPtr<FUAFOutputVariableProviderEntry> Entry = MakeShared<FUAFOutputVariableProviderEntry>();
	Entry->ProviderAsset = InProvider;
	Entry->ProviderKey = InProvider;
	Entry->LiveValues = InProvider->GetOutputVariableDefaults();
	Private::BuildOutputNameToIndex(Entry->LiveValues, Entry->NameToIndex);
	FEntryRecord& Record = Entries.Add(InProvider);
	Record.Entry = MoveTemp(Entry);
	return &Record;
}

TSharedPtr<FUAFOutputVariableProviderHandle> FUAFOutputVariableContext::RegisterVariables(const UUAFRigVMAsset* InProvider)
{
	if (InProvider == nullptr || InProvider->GetOutputVariableDefaults().GetNumPropertiesInBag() == 0)
	{
		return nullptr;
	}
	FEntryRecord* Record = FindOrCreateEntryRecord(InProvider);
	++Record->HandleCount;

	TSharedPtr<FUAFOutputVariableProviderHandle> Handle = MakeShareable(new FUAFOutputVariableProviderHandle());
	Handle->OwningContext = AsWeak();
	Handle->Entry = Record->Entry;
	return Handle;
}

void FUAFOutputVariableContext::HandleReleased(const TSharedPtr<FUAFOutputVariableProviderEntry>& InEntry)
{
	if (!InEntry.IsValid())
	{
		return;
	}
	FEntryRecord* Record = Entries.Find(InEntry->ProviderKey);
	if (Record == nullptr || Record->Entry != InEntry)
	{
		return;
	}
	--Record->HandleCount;
	if (Record->HandleCount <= 0)
	{
		Entries.Remove(InEntry->ProviderKey);
	}
}

const FInstancedPropertyBag* FUAFOutputVariableContext::FindLiveValues(const FAnimNextVariableReference& InVariable) const
{
	const UUAFRigVMAsset* Provider = Private::GetOutputProvider(InVariable);
	if (!Provider)
	{
		return nullptr;
	}
	if (const FEntryRecord* Record = Entries.Find(Provider))
	{
		return &Record->Entry->LiveValues;
	}
	return &Provider->GetOutputVariableDefaults();
}

EPropertyBagResult FUAFOutputVariableContext::ReadLiveVariable(
	const FAnimNextVariableReference& InVariable,
	const FAnimNextParamType& InType,
	TArrayView<uint8> OutValue,
	const FProperty* InDestProperty) const
{
	const FInstancedPropertyBag* Bag = FindLiveValues(InVariable);
	if (Bag == nullptr)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	const int32 VariableIndex = Private::FindVariableIndex(*Bag, InVariable.GetName());
	if (VariableIndex == INDEX_NONE)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	return Private::CopyValueFromBagSlot(*Bag, VariableIndex, InType, OutValue, InDestProperty);
}

EPropertyBagResult FUAFOutputVariableContext::AccessVariableProperty(
	const FAnimNextVariableReference& InVariable,
	TFunctionRef<void(const FProperty*, TArrayView<uint8>)> InFunction)
{
	const UUAFRigVMAsset* Provider = Private::GetOutputProvider(InVariable);
	const FEntryRecord* Record = Provider ? Entries.Find(Provider) : nullptr;
	if (Record == nullptr)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	FUAFOutputVariableProviderEntry& Entry = *Record->Entry;
	const int32* VariableIndex = Entry.NameToIndex.Find(InVariable.GetName());
	if (VariableIndex == nullptr)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	const FPropertyBagPropertyDesc& Desc = Entry.LiveValues.GetPropertyBagStruct()->GetPropertyDescs()[*VariableIndex];
	InFunction(Desc.CachedProperty, TArrayView<uint8>(Entry.GetLiveVariableMemory(InVariable.GetName()), Desc.CachedProperty->GetSize()));
	return EPropertyBagResult::Success;
}

EPropertyBagResult FUAFOutputVariableContext::SetVariable(
	const FAnimNextVariableReference& InVariable,
	const FAnimNextParamType& InType,
	TConstArrayView<uint8> InValue)
{
	EPropertyBagResult CopyResult = EPropertyBagResult::PropertyNotFound;
	AccessVariableProperty(InVariable, [&CopyResult, &InType, InValue](const FProperty* Property, TArrayView<uint8> Memory)
	{
		CopyResult = Private::CopyVariableToProperty(InType, InValue, Property, Memory.GetData());
	});
	return CopyResult;
}

EPropertyBagResult FUAFOutputVariableContext::ReadVariable(
	const FAnimNextVariableReference& InVariable,
	const FAnimNextParamType& InType,
	TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const
{
	const UUAFRigVMAsset* Provider = Private::GetOutputProvider(InVariable);
	if (Provider == nullptr)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	TSharedLock Lock(PublicationLock);
	const FSnapshot* Snapshot = Published.Find(Provider);
	if (Snapshot == nullptr)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	const FInstancedPropertyBag& Bag = Snapshot->Values;
	const int32 VariableIndex = Private::FindVariableIndex(Bag, InVariable.GetName());
	if (VariableIndex == INDEX_NONE)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	return Private::ReadValueFromBagSlot(Bag, VariableIndex, InType, InFunction);
}

void FUAFOutputVariableContext::Publish()
{
	if (Entries.IsEmpty() && Published.IsEmpty() && Staging.IsEmpty())
	{
		return;
	}
	for (const TPair<TObjectKey<const UUAFRigVMAsset>, FEntryRecord>& Pair : Entries)
	{
		const FUAFOutputVariableProviderEntry& Entry = *Pair.Value.Entry;
		FSnapshot& Snapshot = Staging.FindOrAdd(Pair.Key);
		Snapshot.Provider = Entry.ProviderAsset;
		const UPropertyBag* LiveLayout = Entry.LiveValues.GetPropertyBagStruct();
		if (LiveLayout != nullptr && Snapshot.Values.GetPropertyBagStruct() == LiveLayout)
		{
			LiveLayout->CopyScriptStruct(Snapshot.Values.GetMutableValue().GetMemory(), Entry.LiveValues.GetValue().GetMemory());
		}
		else
		{
			Snapshot.Values = Entry.LiveValues;
		}
	}
	for (auto It = Staging.CreateIterator(); It; ++It)
	{
		if (!Entries.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
	{
		TUniqueLock Lock(PublicationLock);
		Swap(Published, Staging);
	}
	// Do not retain removed providers through the recycled buffer if the System
	// pauses before another publication. Readers have finished with this buffer.
	for (auto It = Staging.CreateIterator(); It; ++It)
	{
		if (!Entries.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
}

void FUAFOutputVariableContext::AddReferencedObjects(FReferenceCollector& Collector)
{
	// GC runs with the owning System's execution fenced.
	TUniqueLock Lock(PublicationLock);
	for (const TPair<TObjectKey<const UUAFRigVMAsset>, FEntryRecord>& Pair : Entries)
	{
		FUAFOutputVariableProviderEntry& Entry = *Pair.Value.Entry;
		Collector.AddReferencedObject(Entry.ProviderAsset);
		Collector.AddPropertyReferencesWithStructARO(FInstancedPropertyBag::StaticStruct(), &Entry.LiveValues);
	}
	for (TMap<TObjectKey<const UUAFRigVMAsset>, FSnapshot>* SnapshotMap : { &Published, &Staging })
	{
		for (TPair<TObjectKey<const UUAFRigVMAsset>, FSnapshot>& SnapshotPair : *SnapshotMap)
		{
			Collector.AddReferencedObject(SnapshotPair.Value.Provider);
			Collector.AddPropertyReferencesWithStructARO(FInstancedPropertyBag::StaticStruct(), &SnapshotPair.Value.Values);
		}
	}
}

FString FUAFOutputVariableContext::GetReferencerName() const
{
	return TEXT("FUAFOutputVariableContext");
}

} // namespace UE::UAF
