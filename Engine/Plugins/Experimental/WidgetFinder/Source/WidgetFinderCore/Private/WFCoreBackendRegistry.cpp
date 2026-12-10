// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WFCoreBackendRegistry.h"
#include "IWFCoreStore.h"

namespace UE::WidgetFinder
{
	FBackendRegistry& FBackendRegistry::Get()
	{
		static FBackendRegistry Instance;
		return Instance;
	}

	void FBackendRegistry::RegisterBackend(FBackendDescriptor Backend)
	{
		if (Backend.Id.IsNone() || !Backend.Factory)
		{
			return;
		}

		// In place, to preserve registration order and so the equal-priority tie-break with it.
		if (FBackendEntry* Existing = Backends.FindByPredicate([&Backend](const FBackendEntry& Entry) { return Entry.Id == Backend.Id; }))
		{
			Existing->DisplayName = MoveTemp(Backend.DisplayName);
			Existing->Priority = Backend.Priority;
			Existing->Factory = MoveTemp(Backend.Factory);
		}
		else
		{
			Backends.Add(FBackendEntry{ Backend.Id, MoveTemp(Backend.DisplayName), Backend.Priority, MoveTemp(Backend.Factory) });
		}

		BackendsChangedEvent.Broadcast();
	}

	void FBackendRegistry::UnregisterBackend(FName Id)
	{
		if (Backends.RemoveAll([Id](const FBackendEntry& Entry) { return Entry.Id == Id; }) > 0)
		{
			BackendsChangedEvent.Broadcast();
		}
	}

	bool FBackendRegistry::HasBackend(FName Id) const
	{
		return Backends.ContainsByPredicate([Id](const FBackendEntry& Entry) { return Entry.Id == Id; });
	}

	TArray<FName> FBackendRegistry::GetBackendIds() const
	{
		// StableSort keeps equal priorities in registration order. Sorting pointers avoids copying factories.
		TArray<const FBackendEntry*> Sorted;
		Sorted.Reserve(Backends.Num());
		for (const FBackendEntry& Entry : Backends)
		{
			Sorted.Add(&Entry);
		}
		Sorted.StableSort([](const FBackendEntry& A, const FBackendEntry& B) { return A.Priority > B.Priority; });

		TArray<FName> Ids;
		Ids.Reserve(Sorted.Num());
		for (const FBackendEntry* Entry : Sorted)
		{
			Ids.Add(Entry->Id);
		}
		return Ids;
	}

	FText FBackendRegistry::GetDisplayName(FName Id) const
	{
		const FBackendEntry* Entry = Backends.FindByPredicate([Id](const FBackendEntry& InEntry) { return InEntry.Id == Id; });
		return Entry ? Entry->DisplayName : FText::GetEmpty();
	}

	TUniquePtr<IStore> FBackendRegistry::CreateBackend(FName Id) const
	{
		const FBackendEntry* Entry = Backends.FindByPredicate([Id](const FBackendEntry& InEntry) { return InEntry.Id == Id; });
		return Entry ? Entry->Factory() : nullptr;
	}
}
