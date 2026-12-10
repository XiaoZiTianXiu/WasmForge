// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSceneProviderRegistry.h"
#include "Misc/LazySingleton.h"

namespace UE::Doodle
{

FSceneProviderRegistry& FSceneProviderRegistry::Get()
{
	return TLazySingleton<FSceneProviderRegistry>::Get();
}

FSceneProviderRegistry* FSceneProviderRegistry::TryGet()
{
	return TLazySingleton<FSceneProviderRegistry>::TryGet();
}

void FSceneProviderRegistry::TearDown()
{
	TLazySingleton<FSceneProviderRegistry>::TearDown();
}

bool FSceneProviderRegistry::RegisterProvider(const UObject* InScope, const TWeakInterfacePtr<const IDoodleSceneObjectProvider>& InProvider, TFunction<bool()> InIsValidFunc)
{
	if (!InScope || !InProvider.IsValid())
	{
		return false;
	}

	RemoveStaleEntries();

	if (FEntry* const ExistingEntry = FindEntry(InScope, InProvider))
	{
		ExistingEntry->IsValidFunc = MoveTemp(InIsValidFunc);
		return true;
	}

	Entries.Add(
		{
			.Scope = InScope,
			.ProviderWeak = InProvider,
			.IsValidFunc = MoveTemp(InIsValidFunc),
		});

	OnProvidersChangedDelegate.Broadcast();
	return true;
}

void FSceneProviderRegistry::UnregisterProvider(const UObject* InScope, const TWeakInterfacePtr<const IDoodleSceneObjectProvider>& InProvider)
{
	const FObjectKey ScopeKey(InScope);

	const int32 RemoveCount = Entries.RemoveAll(
		[&ScopeKey, &InProvider](const FEntry& InEntry)
		{
			return InEntry.Scope == ScopeKey && InEntry.ProviderWeak == InProvider;
		});

	if (RemoveCount > 0)
	{
		OnProvidersChangedDelegate.Broadcast();
	}
}

void FSceneProviderRegistry::ForEachProvider(const UObject* InScope, TFunctionRef<void(TWeakInterfacePtr<const IDoodleSceneObjectProvider>)> InCallable)
{
	RemoveStaleEntries();
	const FObjectKey ScopeKey(InScope);

	for (const FEntry& Entry : Entries)
	{
		if (Entry.Scope == ScopeKey)
		{
			InCallable(Entry.ProviderWeak);
		}
	}
}

void FSceneProviderRegistry::SetActiveProviders(const UObject* InScope, TConstArrayView<TWeakInterfacePtr<const IDoodleSceneObjectProvider>> InProviders)
{
	RemoveStaleEntries();
	const FObjectKey ScopeKey(InScope);

	bool bChanged = false;

	for (FEntry& Entry : Entries)
	{
		if (Entry.Scope != ScopeKey)
		{
			continue;
		}

		const bool bActive = InProviders.Contains(Entry.ProviderWeak);
		if (Entry.bActive != bActive)
		{
			Entry.bActive = bActive;
			bChanged = true;
		}
	}

	if (bChanged)
	{
		OnSelectionChangedDelegate.Broadcast();
	}
}

void FSceneProviderRegistry::ForEachActiveProvider(const UObject* InScope, TFunctionRef<void(TWeakInterfacePtr<const IDoodleSceneObjectProvider>)> InCallable)
{
	RemoveStaleEntries();
	const FObjectKey ScopeKey(InScope);

	for (const FEntry& Entry : Entries)
	{
		if (Entry.bActive && Entry.Scope == ScopeKey)
		{
			InCallable(Entry.ProviderWeak);
		}
	}
}

bool FSceneProviderRegistry::FEntry::IsValid() const
{
	return Scope.ResolveObjectPtr()
		&& ProviderWeak.IsValid()
		&& (!IsValidFunc || IsValidFunc());
}

FSceneProviderRegistry::FEntry* FSceneProviderRegistry::FindEntry(const UObject* InScope, const TWeakInterfacePtr<const IDoodleSceneObjectProvider>& InProvider)
{
	const FObjectKey ScopeKey(InScope);

	return Entries.FindByPredicate(
		[&ScopeKey, &InProvider](const FEntry& InEntry)
		{
			return InEntry.Scope == ScopeKey && InEntry.ProviderWeak == InProvider;
		});
}

void FSceneProviderRegistry::RemoveStaleEntries()
{
	Entries.RemoveAll(
		[](const FEntry& InEntry)
		{
			return !InEntry.IsValid();
		});
}

} // UE::Doodle
