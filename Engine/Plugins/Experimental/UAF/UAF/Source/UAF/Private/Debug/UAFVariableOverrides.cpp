// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debug/UAFVariableOverrides.h"

#if UAF_VARIABLE_OVERRIDES_ENABLED

#include "Misc/Optional.h"
#include "Templates/ValueOrError.h"
#include "UAFAssetInstance.h"
#include "UObject/UObjectGlobals.h"

namespace UE::UAF::Debug
{

namespace Private
{

// Matches a variable against a user supplied path. An unqualified path matches on variable name alone.
// a qualified one must also match the declaring asset, either by name or by full path so two same-named variables can be distinguished.
static bool DoesPathMatch(const FAnimNextVariableReference& InVariable, FStringView InPropertyPath)
{
	int32 SeparatorIndex = INDEX_NONE;
	if (!InPropertyPath.FindLastChar(TEXT('.'), SeparatorIndex))
	{
		return InVariable.GetName().ToString() == InPropertyPath;
	}

	const FStringView AssetPart = InPropertyPath.Left(SeparatorIndex);
	const FStringView VariablePart = InPropertyPath.RightChop(SeparatorIndex + 1);

	if (InVariable.GetName().ToString() != VariablePart)
	{
		return false;
	}

	const UObject* SourceObject = InVariable.GetObject().Get();
	if (SourceObject == nullptr)
	{
		return false;
	}

	return SourceObject->GetName() == AssetPart || SourceObject->GetPathName() == AssetPart;
}

} // end namespace Private

bool FUAFVariableOverrides::SetOverride(const FUAFAssetInstance& InInstance, FStringView InPropertyPath, FStringView InValue, FString& OutError)
{
	// Resolving against the live system rather than editor data so this can work in a standalone game
	FAnimNextVariableReference MatchedVariable;
	FAnimNextParamType MatchedType;
	EUAFVariableScope MatchedScope = EUAFVariableScope::Internal;
	int32 NumMatches = 0;

	InInstance.DebugForEachVariable([&InPropertyPath, &MatchedVariable, &MatchedType, &MatchedScope, &NumMatches](const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, EUAFVariableScope InScope)
	{
		if (Private::DoesPathMatch(InVariable, InPropertyPath))
		{
			MatchedVariable = InVariable;
			MatchedType = InType;
			MatchedScope = InScope;
			++NumMatches;
		}
	});

	if (NumMatches == 0)
	{
		OutError = FString::Printf(TEXT("No variable matching '%.*s' on this system"), InPropertyPath.Len(), InPropertyPath.GetData());
		return false;
	}

	if (NumMatches > 1)
	{
		OutError = FString::Printf(TEXT("'%.*s' matches %d variables; qualify it as Asset.Variable"), InPropertyPath.Len(), InPropertyPath.GetData(), NumMatches);
		return false;
	}

	if (!MatchedType.IsValid())
	{
		OutError = FString::Printf(TEXT("'%.*s' has no usable type"), InPropertyPath.Len(), InPropertyPath.GetData());
		return false;
	}

	UE::TWriteScopeLock ScopeLock(Lock);

	int32 EntryIndex = Entries.IndexOfByPredicate([&MatchedVariable](const FEntry& InEntry)
	{
		return InEntry.Variable == MatchedVariable;
	});

	const bool bIsNewEntry = EntryIndex == INDEX_NONE;
	if (bIsNewEntry)
	{
		FEntry& NewEntry = Entries.AddDefaulted_GetRef();
		NewEntry.Variable = MatchedVariable;
		NewEntry.Type = MatchedType;
		NewEntry.ValueName = FName(*FString::Printf(TEXT("%s_%d"), *MatchedVariable.GetName().ToString(), NextValueSlotId++));
		EntryIndex = Entries.Num() - 1;
	}

	FEntry& Entry = Entries[EntryIndex];

	// The asset can be recompiled with a different type or scope under a surviving override
	Entry.Type = MatchedType;
	Entry.Scope = MatchedScope;

	const FPropertyBagPropertyDesc Desc(Entry.ValueName, MatchedType.GetContainerType(), MatchedType.GetValueType(), MatchedType.GetValueTypeObject());
	Values.AddProperties({ Desc });

	if (bIsNewEntry)
	{
		// Capture what the variable held before anything overwrote it, so clearing can put it back.
		// Only on create: by the time an existing override is edited, the variable already holds the
		// override and capturing again would lose the real value for good.
		Originals.AddProperties({ Desc });
		CaptureOriginal(InInstance, Entry);
	}

	// Read back after AddProperties so the string is guaranteed to round trip through the slot's
	// current type, even where a recompile changed that type under the override
	TOptional<FString> PreviousValue;
	if (!bIsNewEntry)
	{
		TValueOrError<FString, EPropertyBagResult> CurrentValue = Values.GetValueSerializedString(Entry.ValueName);
		if (CurrentValue.HasValue())
		{
			PreviousValue = CurrentValue.StealValue();
		}
	}

	const EPropertyBagResult Result = Values.SetValueSerializedString(Entry.ValueName, FString(InValue));
	if (Result != EPropertyBagResult::Success)
	{
		if (bIsNewEntry)
		{
			// Nothing was overridden before this call, so leave nothing behind. Dropping Originals
			// with it is safe precisely because CaptureOriginal ran in this call.
			Values.RemovePropertyByName(Entry.ValueName);
			Originals.RemovePropertyByName(Entry.ValueName);
			Entries.RemoveAt(EntryIndex);
		}
		else if (PreviousValue.IsSet())
		{
			// A rejected value must not cost the override that was already working. Restoring is not
			// merely tidiness: a failed import can leave the slot partially written.
			Values.SetValueSerializedString(Entry.ValueName, *PreviousValue);
		}

		OutError = FString::Printf(TEXT("Could not read '%.*s' as %s"), InValue.Len(), InValue.GetData(), *MatchedType.ToString());
		return false;
	}

	return true;
}

void FUAFVariableOverrides::CaptureOriginal(const FUAFAssetInstance& InInstance, const FEntry& InEntry)
{
	const UPropertyBag* BagStruct = Originals.GetPropertyBagStruct();
	uint8* BagMemory = Originals.GetMutableValue().GetMemory();
	if (BagStruct == nullptr || BagMemory == nullptr)
	{
		return;
	}

	const FPropertyBagPropertyDesc* Desc = BagStruct->FindPropertyDescByName(InEntry.ValueName);
	if (Desc == nullptr || Desc->CachedProperty == nullptr)
	{
		return;
	}

	uint8* ValueMemory = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(BagMemory);
	InInstance.GetVariable(InEntry.Variable, InEntry.Type, TArrayView<uint8>(ValueMemory, Desc->CachedProperty->GetElementSize()));
}

void FUAFVariableOverrides::RestoreOriginal(const FUAFAssetInstance& InInstance, const FEntry& InEntry) const
{
	const UPropertyBag* BagStruct = Originals.GetPropertyBagStruct();
	const uint8* BagMemory = Originals.GetValue().GetMemory();
	if (BagStruct == nullptr || BagMemory == nullptr)
	{
		return;
	}

	const FPropertyBagPropertyDesc* Desc = BagStruct->FindPropertyDescByName(InEntry.ValueName);
	if (Desc == nullptr || Desc->CachedProperty == nullptr)
	{
		return;
	}

	const uint8* ValueMemory = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(BagMemory);
	InInstance.DebugSetVariableAnyScope(InEntry.Variable, InEntry.Type, TConstArrayView<uint8>(ValueMemory, Desc->CachedProperty->GetElementSize()));
}

bool FUAFVariableOverrides::ClearOverride(FStringView InPropertyPath, const FUAFAssetInstance* InInstance)
{
	UE::TWriteScopeLock ScopeLock(Lock);

	const int32 EntryIndex = FindEntryIndex(InPropertyPath);
	if (EntryIndex == INDEX_NONE)
	{
		return false;
	}

	if (InInstance != nullptr)
	{
		RestoreOriginal(*InInstance, Entries[EntryIndex]);
	}

	Values.RemovePropertyByName(Entries[EntryIndex].ValueName);
	Originals.RemovePropertyByName(Entries[EntryIndex].ValueName);
	Entries.RemoveAt(EntryIndex);

	return true;
}

void FUAFVariableOverrides::ClearAllOverrides(const FUAFAssetInstance* InInstance)
{
	UE::TWriteScopeLock ScopeLock(Lock);

	if (InInstance != nullptr)
	{
		for (const FEntry& Entry : Entries)
		{
			RestoreOriginal(*InInstance, Entry);
		}
	}

	Entries.Reset();
	Values.Reset();
	Originals.Reset();
}

bool FUAFVariableOverrides::IsEmpty() const
{
	UE::TReadScopeLock ScopeLock(Lock);

	return Entries.IsEmpty();
}

void FUAFVariableOverrides::ApplyOverrides(const FUAFAssetInstance& InInstance, EVariableOverrideApplyPhase InPhase) const
{
	UE::TReadScopeLock ScopeLock(Lock);

	const UPropertyBag* BagStruct = Values.GetPropertyBagStruct();
	const uint8* BagMemory = Values.GetValue().GetMemory();
	if (BagStruct == nullptr || BagMemory == nullptr)
	{
		return;
	}

	for (const FEntry& Entry : Entries)
	{
		const EVariableOverrideApplyPhase EntryPhase = UE::UAF::IsExternallyAccessible(Entry.Scope) ? EVariableOverrideApplyPhase::InputScope : EVariableOverrideApplyPhase::InstanceScopes;
		if (EntryPhase != InPhase)
		{
			continue;
		}

		const FPropertyBagPropertyDesc* Desc = BagStruct->FindPropertyDescByName(Entry.ValueName);
		if (Desc == nullptr || Desc->CachedProperty == nullptr)
		{
			continue;
		}

		const uint8* ValueMemory = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(BagMemory);
		InInstance.DebugSetVariableAnyScope(Entry.Variable, Entry.Type, TConstArrayView<uint8>(ValueMemory, Desc->CachedProperty->GetElementSize()));
	}
}

void FUAFVariableOverrides::ForEachOverride(TFunctionRef<void(const FAnimNextVariableReference&, EUAFVariableScope, const FString&)> InFunction) const
{
	UE::TReadScopeLock ScopeLock(Lock);

	for (const FEntry& Entry : Entries)
	{
		const TValueOrError<FString, EPropertyBagResult> Value = Values.GetValueSerializedString(Entry.ValueName);
		InFunction(Entry.Variable, Entry.Scope, Value.HasValue() ? Value.GetValue() : FString());
	}
}

void FUAFVariableOverrides::AddReferencedObjects(FReferenceCollector& Collector)
{
	// Exclusive rather than shared: the collector may null out references it visits
	UE::TWriteScopeLock ScopeLock(Lock);

	Collector.AddPropertyReferencesWithStructARO(FInstancedPropertyBag::StaticStruct(), &Values);
	Collector.AddPropertyReferencesWithStructARO(FInstancedPropertyBag::StaticStruct(), &Originals);

	for (FEntry& Entry : Entries)
	{
		Collector.AddPropertyReferencesWithStructARO(FAnimNextVariableReference::StaticStruct(), &Entry.Variable);
	}
}

int32 FUAFVariableOverrides::FindEntryIndex(FStringView InPropertyPath) const
{
	return Entries.IndexOfByPredicate([&InPropertyPath](const FEntry& InEntry)
	{
		return Private::DoesPathMatch(InEntry.Variable, InPropertyPath);
	});
}

} // end namespace UE::UAF::Debug

#endif // UAF_VARIABLE_OVERRIDES_ENABLED
