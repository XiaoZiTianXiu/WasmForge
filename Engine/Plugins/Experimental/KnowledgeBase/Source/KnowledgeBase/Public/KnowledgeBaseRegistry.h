// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "CoreTypes.h"
#include "HAL/CriticalSection.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Types/KnowledgeBaseEntry.h"
#include "Types/KnowledgeBaseInfo.h"
#include "Types/KnowledgeBaseQuery.h"
#include "UObject/NameTypes.h"

namespace UE::KnowledgeBase
{
	class FKnowledgeBaseDatabase;
	class IKnowledgeBaseProvider;

	/**
	 * Owns the registered providers and the databases built from them.
	 *
	 * Every call here is safe to make from any thread, but one lock covers the whole registry and a cold
	 * query holds it through the provider's Build and the index build. While that runs, every other call
	 * waits, so a Build must not block on another thread that might itself call the registry. Enrichment
	 * runs after the lock is released, except for a query a Build makes itself, which still sits inside the
	 * outer build's lock. A provider the registry drops is destroyed after the lock is released, so a
	 * provider's destructor never runs under it. A dropped index is closed where it is dropped, which may be
	 * under the lock; that is a bounded in-memory SQLite close with no callback into other code. A provider's
	 * own write surface, reached through FindProvider, documents its own thread safety.
	 */
	class FKnowledgeBaseRegistry
	{
	public:
		/**
		 * The longest alias a tool, marker or config entry may declare. Below what an FName can hold, with room
		 * for the "-N" suffix discovery adds to a colliding alias, so an alias that registers today also
		 * registers from its marker after a restart. RegisterProvider itself accepts anything an FName can hold.
		 */
		static constexpr int32 MaxAliasLength = NAME_SIZE - 8;

		static KNOWLEDGEBASE_API FKnowledgeBaseRegistry& Get();

		/**
		 * Declares intent only; Build is deferred to the first query against the alias. Returns false, with a
		 * warning, for an alias that is None or too long for an FName. A module that registers a provider must
		 * unregister it in its own ShutdownModule: it unloads before this one, and a provider it leaves behind is
		 * destroyed from an unloaded module.
		 */
		KNOWLEDGEBASE_API bool RegisterProvider(TSharedRef<IKnowledgeBaseProvider> Provider);
		KNOWLEDGEBASE_API void UnregisterProvider(FName Alias);

		/** Releases every provider and built database. Called by the module on shutdown, while SQLite is still up. */
		KNOWLEDGEBASE_API void Shutdown();

		/** Drops the built database; the next query rebuilds it. */
		KNOWLEDGEBASE_API void Invalidate(FName Alias);

		/** Builds on demand if not yet built, or always if the provider requests it. */
		KNOWLEDGEBASE_API FKnowledgeBaseQueryResult Query(const FKnowledgeBaseQuery& InQuery);

		/**
		 * Looks up one entry by id, with its body untruncated. Builds the base if needed.
		 * OutEntry is left untouched when the base or the id is unknown, or the id is empty.
		 */
		KNOWLEDGEBASE_API bool GetEntry(FName Base, const FString& EntryId, FKnowledgeBaseEntry& OutEntry, FString& OutError);

		/**
		 * Returns the distinct tags in a base with how many entries carry each, most common first. Builds the
		 * base if needed, exactly as Query does, because tags exist only once entries have been written.
		 *
		 * InPrefix keeps only tags starting with it, so a namespaced family such as "layer:" can be listed
		 * on its own; empty keeps every tag. A limit at or below zero returns all of them.
		 */
		KNOWLEDGEBASE_API bool GetTagCounts(FName Base, const FString& InPrefix, int32 InLimit, TArray<FKnowledgeBaseTagCount>& OutTags, FString& OutError);

		/** Returns the registered aliases with their descriptions and consumers. Builds nothing, so it is cheap to call often. */
		KNOWLEDGEBASE_API TArray<FKnowledgeBaseInfo> GetRegisteredBases() const;

		KNOWLEDGEBASE_API bool IsProviderRegistered(FName Alias) const;

		/** Returns the registered provider for an alias, or null. Downcast through the provider class's Cast to reach provider-specific writes. */
		KNOWLEDGEBASE_API TSharedPtr<IKnowledgeBaseProvider> FindProvider(FName Alias) const;

	private:
		struct FRegisteredBase
		{
			TSharedPtr<IKnowledgeBaseProvider> Provider;
			TUniquePtr<FKnowledgeBaseDatabase> Database;

			/** Bumped by Invalidate, so a build that an invalidation overtook is discarded rather than installed. */
			uint32 InvalidationCount = 0;
		};

		/**
		 * Returns the base's database, built first if the provider has not been asked yet or wants a fresh one.
		 * Requires BasesLock to be held. Null with OutError set when the alias is unknown or the build failed.
		 * OutKeepAlive receives the provider that built, so a caller declaring it outside its lock scope lets a
		 * provider replaced mid-build be destroyed after the lock is released rather than under it.
		 */
		FKnowledgeBaseDatabase* GetOrBuildDatabase(FName Base, TSharedPtr<IKnowledgeBaseProvider>& OutKeepAlive, FString& OutError);

		mutable FCriticalSection BasesLock;
		TMap<FName, TUniquePtr<FRegisteredBase>> Bases;

		/** Aliases whose Build is running on this thread. The lock is recursive, so a Build that queries its own base would otherwise rebuild it without end. */
		TSet<FName> Building;
	};
}
