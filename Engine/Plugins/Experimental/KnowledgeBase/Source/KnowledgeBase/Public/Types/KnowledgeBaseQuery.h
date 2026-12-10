// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Types/KnowledgeBaseEntry.h"
#include "UObject/NameTypes.h"

namespace UE::KnowledgeBase
{
	/** A query against one registered base. */
	struct FKnowledgeBaseQuery
	{
		/** Required. A registered alias. */
		FName Base;

		/**
		 * Optional free text. Split into words the way FTS5 does and matched as plain terms; FTS5 query syntax
		 * is never interpreted. Empty returns entries unranked.
		 */
		FString Text;

		/** Optional exact entry id. Set to retrieve one known entry rather than search. */
		FString Id;

		/** Optional. All listed tags must be present on an entry for it to match. */
		TArray<FString> Tags;

		/** Maximum entries to return. At or below zero returns all of them. */
		int32 Limit = 20;

		/** When false, bodies over a provider-agnostic threshold are truncated. */
		bool bFullBodies = false;
	};

	/** One ranked hit. */
	struct FKnowledgeBaseResultEntry
	{
		FKnowledgeBaseEntry Entry;

		/** BM25 relevance. Lower is better, matching FTS5. Zero when the query carried no text. */
		double Rank = 0.0;

		/** True if Entry.Body was shortened because bFullBodies was false. */
		bool bBodyTruncated = false;
	};

	struct FKnowledgeBaseQueryResult
	{
		TArray<FKnowledgeBaseResultEntry> Entries;

		/** Set when the base could not be resolved or built; Entries is empty in that case. */
		FString Error;

		bool IsValid() const
		{
			return Error.IsEmpty();
		}
	};
}
