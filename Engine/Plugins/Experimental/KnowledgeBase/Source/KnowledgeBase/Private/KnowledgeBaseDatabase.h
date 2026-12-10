// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "SQLiteDatabase.h"
#include "Types/KnowledgeBaseEntry.h"
#include "Types/KnowledgeBaseInfo.h"
#include "Types/KnowledgeBaseQuery.h"

namespace UE::KnowledgeBase
{
	/**
	 * An in-memory SQLite index over one base. Never persisted, never the source of truth: it is rebuilt
	 * from the provider whenever it is dropped.
	 */
	class FKnowledgeBaseDatabase
	{
	public:
		FKnowledgeBaseDatabase() = default;
		~FKnowledgeBaseDatabase();

		FKnowledgeBaseDatabase(const FKnowledgeBaseDatabase&) = delete;
		FKnowledgeBaseDatabase& operator=(const FKnowledgeBaseDatabase&) = delete;

		/** Opens ":memory:", creates the schema and inserts the entries. Ids that collide are suffixed, not dropped. */
		bool Build(TConstArrayView<FKnowledgeBaseEntry> Entries, FString& OutError);

		bool IsValid() const;

		int32 GetNumEntries() const
		{
			return NumEntries;
		}

		FKnowledgeBaseQueryResult Query(const FKnowledgeBaseQuery& InQuery) const;

		/**
		 * Returns the distinct tags with the number of entries carrying each, most common first and alphabetical
		 * within a count. An empty prefix keeps every tag; a limit at or below zero returns all of them.
		 */
		bool GetTagCounts(const FString& InPrefix, int32 InLimit, TArray<FKnowledgeBaseTagCount>& OutTags, FString& OutError) const;

	private:
		bool CreateSchema(FString& OutError);
		bool InsertEntries(TConstArrayView<FKnowledgeBaseEntry> Entries, FString& OutError);

		/** Runs one pass with a built FTS5 match expression, or none. Query runs it twice with the terms combined differently. */
		FKnowledgeBaseQueryResult QueryWithMatch(const FKnowledgeBaseQuery& InQuery, const FString& MatchExpression) const;

		/**
		 * Splits and folds Text with the index's own FTS5 tokenizer, so a term this code counts or quotes is
		 * exactly a term FTS5 matches on. Empty text, or text made only of separators, yields no tokens.
		 */
		bool TokenizeWithIndex(const FString& Text, TArray<FString>& OutTokens, FString& OutError) const;

		mutable FSQLiteDatabase Database;
		int32 NumEntries = 0;
	};
}
