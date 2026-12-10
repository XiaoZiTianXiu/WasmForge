// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KnowledgeBaseRegistry.h"

#include "KnowledgeBaseDatabase.h"
#include "KnowledgeBaseLog.h"
#include "KnowledgeBaseProvider.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"

namespace UE::KnowledgeBase
{

FKnowledgeBaseRegistry& FKnowledgeBaseRegistry::Get()
{
	static FKnowledgeBaseRegistry Registry;
	return Registry;
}

bool FKnowledgeBaseRegistry::RegisterProvider(TSharedRef<IKnowledgeBaseProvider> Provider)
{
	const FName Alias = Provider->GetAlias();
	if (Alias.IsNone())
	{
		UE_LOGF(LogKnowledgeBase, Warning, "Refusing to register a provider with no alias.");
		return false;
	}

	// The FName already exists, so the only thing left to refuse is a name the table could not have made.
	if (Alias.GetStringLength() >= NAME_SIZE)
	{
		UE_LOGF(LogKnowledgeBase, Warning, "Refusing to register a provider whose alias is %d characters or longer.", NAME_SIZE);
		return false;
	}

	// The replaced entry is destroyed after the lock is released, as everywhere here: it may hold the last
	// reference to another module's provider, whose destructor must not run under the registry lock.
	TUniquePtr<FRegisteredBase> Replaced;
	{
		FScopeLock Lock(&BasesLock);
		if (Bases.RemoveAndCopyValue(Alias, Replaced))
		{
			UE_LOGF(LogKnowledgeBase, Warning,
				"Alias '%ls' is already registered ('%ls'); replacing it with '%ls'.",
				*Alias.ToString(), *Replaced->Provider->GetDescription(), *Provider->GetDescription());
		}

		TUniquePtr<FRegisteredBase> Base = MakeUnique<FRegisteredBase>();
		Base->Provider = Provider;
		Bases.Add(Alias, MoveTemp(Base));
	}

	return true;
}

void FKnowledgeBaseRegistry::UnregisterProvider(FName Alias)
{
	TUniquePtr<FRegisteredBase> Removed;
	{
		FScopeLock Lock(&BasesLock);
		Bases.RemoveAndCopyValue(Alias, Removed);
	}
}

void FKnowledgeBaseRegistry::Shutdown()
{
	// Moved out before destruction so provider destructors and SQLite closes run without the lock held,
	// and before SQLiteCore, which this module depends on, has shut the library down.
	TMap<FName, TUniquePtr<FRegisteredBase>> Released;
	{
		FScopeLock Lock(&BasesLock);
		Released = MoveTemp(Bases);
		Bases.Reset();
	}

	for (const TPair<FName, TUniquePtr<FRegisteredBase>>& Pair : Released)
	{
		UE_LOGF(LogKnowledgeBase, Verbose, "Provider '%ls' was still registered at shutdown; releasing it.", *Pair.Key.ToString());
	}
}

void FKnowledgeBaseRegistry::Invalidate(FName Alias)
{
	TUniquePtr<FKnowledgeBaseDatabase> Dropped;
	{
		FScopeLock Lock(&BasesLock);
		if (TUniquePtr<FRegisteredBase>* Base = Bases.Find(Alias))
		{
			Dropped = MoveTemp((*Base)->Database);
			++(*Base)->InvalidationCount;
		}
	}
}

bool FKnowledgeBaseRegistry::IsProviderRegistered(FName Alias) const
{
	FScopeLock Lock(&BasesLock);
	return Bases.Contains(Alias);
}

TSharedPtr<IKnowledgeBaseProvider> FKnowledgeBaseRegistry::FindProvider(FName Alias) const
{
	FScopeLock Lock(&BasesLock);
	const TUniquePtr<FRegisteredBase>* Base = Bases.Find(Alias);
	return Base != nullptr ? (*Base)->Provider : nullptr;
}

bool FKnowledgeBaseRegistry::GetEntry(FName Base, const FString& EntryId, FKnowledgeBaseEntry& OutEntry, FString& OutError)
{
	// An empty id is not a filter, so the query below would hand back the alphabetically first entry.
	if (EntryId.IsEmpty())
	{
		OutError = FString::Printf(TEXT("No entry id given for base '%s'."), *Base.ToString());
		return false;
	}

	// Routed through Query so the lazy-build and rebuild policies stay in one place.
	FKnowledgeBaseQuery EntryQuery;
	EntryQuery.Base = Base;
	EntryQuery.Limit = 1;
	EntryQuery.bFullBodies = true;
	EntryQuery.Id = EntryId;

	const FKnowledgeBaseQueryResult Result = Query(EntryQuery);
	if (!Result.IsValid())
	{
		OutError = Result.Error;
		return false;
	}

	if (Result.Entries.IsEmpty())
	{
		OutError = FString::Printf(TEXT("No entry '%s' in base '%s'."), *EntryId, *Base.ToString());
		return false;
	}

	OutEntry = Result.Entries[0].Entry;
	return true;
}

FKnowledgeBaseDatabase* FKnowledgeBaseRegistry::GetOrBuildDatabase(FName Base, TSharedPtr<IKnowledgeBaseProvider>& OutKeepAlive, FString& OutError)
{
	TUniquePtr<FRegisteredBase>* Found = Bases.Find(Base);
	if (Found == nullptr)
	{
		OutError = FString::Printf(TEXT("No knowledge base registered for alias '%s'."), *Base.ToString());
		return nullptr;
	}

	FRegisteredBase& Registered = **Found;
	if (Registered.Provider->ShouldRebuildEveryQuery())
	{
		Registered.Database.Reset();
	}

	if (Registered.Database.IsValid() && Registered.Provider->IsBuildStale())
	{
		UE_LOGF(LogKnowledgeBase, Verbose, "Base '%ls' changed since it was built; rebuilding.", *Base.ToString());
		Registered.Database.Reset();
	}

	if (Registered.Database.IsValid())
	{
		return Registered.Database.Get();
	}

	// By value, in the caller's keep-alive: the lock is recursive, so a Build on this thread may register,
	// unregister or invalidate and rehash the map under Registered. Whatever it did is checked before the
	// result is installed, and if it dropped the provider this reference keeps it alive until the caller has
	// released the lock.
	OutKeepAlive = Registered.Provider;
	const TSharedPtr<IKnowledgeBaseProvider>& Provider = OutKeepAlive;
	const uint32 InvalidationCountBefore = Registered.InvalidationCount;

	// A nested query of this alias from inside its own Build (directly, or through another base that queries
	// back) would find no database and start the build again, with no exit until the stack ran out.
	if (Building.Contains(Base))
	{
		OutError = FString::Printf(TEXT("Base '%s' is already building; a provider's Build must not query its own base, directly or through another base."), *Base.ToString());
		UE_LOGF(LogKnowledgeBase, Error, "%ls", *OutError);
		return nullptr;
	}

	Building.Add(Base);
	ON_SCOPE_EXIT
	{
		Building.Remove(Base);
	};

	TArray<FKnowledgeBaseEntry> Entries;
	Provider->Build(Entries);

	TUniquePtr<FKnowledgeBaseDatabase> Database = MakeUnique<FKnowledgeBaseDatabase>();
	FString BuildError;
	if (!Database->Build(Entries, BuildError))
	{
		OutError = FString::Printf(TEXT("Failed to build base '%s': %s"), *Base.ToString(), *BuildError);
		UE_LOGF(LogKnowledgeBase, Error, "%ls", *OutError);
		return nullptr;
	}

	Found = Bases.Find(Base);
	if (Found == nullptr || (*Found)->Provider != Provider)
	{
		OutError = FString::Printf(TEXT("Base '%s' was unregistered or replaced while it was building; query again."), *Base.ToString());
		UE_LOGF(LogKnowledgeBase, Warning, "%ls", *OutError);
		return nullptr;
	}

	if ((*Found)->InvalidationCount != InvalidationCountBefore)
	{
		OutError = FString::Printf(TEXT("Base '%s' was invalidated while it was building; query again."), *Base.ToString());
		UE_LOGF(LogKnowledgeBase, Warning, "%ls", *OutError);
		return nullptr;
	}

	UE_LOGF(LogKnowledgeBase, Verbose, "Built base '%ls' with %d entries.",
		*Base.ToString(), Database->GetNumEntries());

	(*Found)->Database = MoveTemp(Database);
	return (*Found)->Database.Get();
}

FKnowledgeBaseQueryResult FKnowledgeBaseRegistry::Query(const FKnowledgeBaseQuery& InQuery)
{
	FKnowledgeBaseQueryResult Result;
	TSharedPtr<IKnowledgeBaseProvider> Enricher;
	TSharedPtr<IKnowledgeBaseProvider> KeepAlive;
	{
		FScopeLock Lock(&BasesLock);

		const FKnowledgeBaseDatabase* Database = GetOrBuildDatabase(InQuery.Base, KeepAlive, Result.Error);
		if (Database == nullptr)
		{
			return Result;
		}

		Result = Database->Query(InQuery);

		// Enrichment may load an asset, so only a single full-body read (GetEntry's shape) pays for it, never
		// a search over twenty hits the caller is still skimming.
		if (!InQuery.Id.IsEmpty() && InQuery.bFullBodies && Result.IsValid() && Result.Entries.Num() == 1)
		{
			Enricher = Bases.FindChecked(InQuery.Base)->Provider;
		}
	}

	// Outside the lock: a load may wait on another thread that needs the registry, and nothing here reads
	// the map any more.
	if (Enricher.IsValid())
	{
		Enricher->LazyEnrichEntry(InQuery.Id, Result.Entries[0].Entry);
	}

	return Result;
}

bool FKnowledgeBaseRegistry::GetTagCounts(FName Base, const FString& InPrefix, int32 InLimit, TArray<FKnowledgeBaseTagCount>& OutTags, FString& OutError)
{
	TSharedPtr<IKnowledgeBaseProvider> KeepAlive;
	bool bResult = false;
	{
		FScopeLock Lock(&BasesLock);

		const FKnowledgeBaseDatabase* Database = GetOrBuildDatabase(Base, KeepAlive, OutError);
		bResult = Database != nullptr && Database->GetTagCounts(InPrefix, InLimit, OutTags, OutError);
	}

	return bResult;
}

TArray<FKnowledgeBaseInfo> FKnowledgeBaseRegistry::GetRegisteredBases() const
{
	FScopeLock Lock(&BasesLock);

	TArray<FKnowledgeBaseInfo> Infos;
	Infos.Reserve(Bases.Num());

	for (const TPair<FName, TUniquePtr<FRegisteredBase>>& Pair : Bases)
	{
		FKnowledgeBaseInfo& Info = Infos.AddDefaulted_GetRef();
		Info.Alias = Pair.Key;
		Info.Description = Pair.Value->Provider->GetDescription();
		Info.Kind = Pair.Value->Provider->GetKind();
		Info.Consumers = Pair.Value->Provider->GetConsumers();
		Info.bWritable = Pair.Value->Provider->IsWritable();
		Info.bBuilt = Pair.Value->Database.IsValid();
		Info.NumEntries = Info.bBuilt ? Pair.Value->Database->GetNumEntries() : 0;
	}

	return Infos;
}

}
