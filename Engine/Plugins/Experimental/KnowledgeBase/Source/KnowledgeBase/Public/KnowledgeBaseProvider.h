// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Types/KnowledgeBaseEntry.h"
#include "Types/KnowledgeBaseInfo.h"
#include "UObject/NameTypes.h"

namespace UE::KnowledgeBase
{
	/** The write half of a provider whose source of truth can be written back to. Reached through AsWritable. */
	class IWritableKnowledgeBaseProvider
	{
	public:
		virtual ~IWritableKnowledgeBaseProvider() = default;

		/**
		 * Creates or replaces one structured entry, then invalidates the base. A non-empty Entry.Id must already
		 * be in the base: it is replaced where it lives and GroupId is ignored, and an id the base does not hold
		 * fails rather than creating a second entry under a stale or misspelled id. An empty Entry.Id creates a
		 * new entry in the group GroupId names (for a markdown base, a file stem) under an id derived from the
		 * summary; OutWrittenId is the id it was stored under. A "_parent" member in Entry.Body is dropped,
		 * since the base writes its own.
		 */
		virtual bool WriteEntry(const FString& GroupId, const FKnowledgeBaseEntry& Entry, FString& OutError, FString& OutWrittenId) = 0;
	};

	/** A source of knowledge. Implementations live in the domains they describe and register at module startup. */
	class IKnowledgeBaseProvider
	{
	public:
		virtual ~IKnowledgeBaseProvider() = default;

		/** Returns the stable alias used by queries, e.g. "controlrig.nodes". */
		virtual FName GetAlias() const = 0;

		/**
		 * Returns what this base is for. It is the only thing an agent has to choose a base by, so say what the
		 * entries are, what question they answer, what is left out, and the tag vocabulary a query must spell.
		 */
		virtual FString GetDescription() const = 0;

		/** Returns the tools that read, write or take their vocabulary from this base: where a hit goes next. Empty when nothing in code consumes it. */
		virtual TArray<FKnowledgeBaseConsumerInfo> GetConsumers() const
		{
			return TArray<FKnowledgeBaseConsumerInfo>();
		}

		/**
		 * Populates the base. Called on first query after registration or invalidation, on the querying thread
		 * and under the registry lock, so it must not wait on another thread that could call the registry and
		 * must not register or create bases itself, and must not query its own base, directly or through another
		 * base: that nested query fails rather than rebuilding, and any enrichment it triggers runs under the
		 * outer lock. Tags are deduplicated by the index, so a repeated tag is
		 * harmless.
		 */
		virtual void Build(TArray<FKnowledgeBaseEntry>& OutEntries) = 0;

		/**
		 * Returns true when the source has changed since Build, so the cached index is dropped and rebuilt
		 * before the query is served. Called on every query that finds a cached index, under the registry lock,
		 * so it must be far cheaper than Build: one listing or stat of the source, never a read or a parse, and
		 * never one call per item. The cheap middle ground between a snapshot that never notices an edit and
		 * ShouldRebuildEveryQuery.
		 */
		virtual bool IsBuildStale() const
		{
			return false;
		}

		/** Returns true to rebuild on every query. A warm base is a snapshot, so a provider over mutable state with no invalidation hook or staleness check must. */
		virtual bool ShouldRebuildEveryQuery() const
		{
			return false;
		}

		/** Returns what this base is built from, e.g. "derived" or "markdown". Display only; GetProviderClassName is the type test. */
		virtual FString GetKind() const
		{
			return TEXT("derived");
		}

		/**
		 * Returns the concrete class's name, so a caller holding the interface can downcast without RTTI; see
		 * FMarkdownKnowledgeBaseProvider::Cast. None for a class that does not take part.
		 */
		virtual FName GetProviderClassName() const
		{
			return NAME_None;
		}

		/**
		 * Adds to one entry's body what indexing the whole base could not afford to gather, e.g. anything
		 * that needs the asset loaded. Called only for a full-body read of one entry, never for a search, on
		 * the querying thread. The registry lock is released first, unless the query was made from inside
		 * another base's Build, which still holds it; so do not wait here on a thread that may call the
		 * registry, and a provider that must load on the game thread checks the thread itself. The result
		 * goes to the caller and is not kept by the base; a provider that caches
		 * it owns invalidating that cache, because the base's rebuild does not. Returning false leaves the
		 * entry as Build wrote it.
		 */
		virtual bool LazyEnrichEntry(const FString& InEntryId, FKnowledgeBaseEntry& InOutEntry)
		{
			return false;
		}

		/** Returns this provider as a writable one, or null. Overriding this is the only way a base becomes writable. */
		virtual IWritableKnowledgeBaseProvider* AsWritable()
		{
			return nullptr;
		}

		/** Derived from AsWritable rather than overridable, so what is listed as writable is what accepts a write. */
		bool IsWritable() const
		{
			return const_cast<IKnowledgeBaseProvider*>(this)->AsWritable() != nullptr;
		}
	};
}
