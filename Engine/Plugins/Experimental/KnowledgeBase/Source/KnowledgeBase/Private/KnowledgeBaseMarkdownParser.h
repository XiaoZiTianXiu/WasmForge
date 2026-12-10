// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Internationalization/LocKeyFuncs.h"

namespace UE::KnowledgeBase
{
	class FMarkdownDocument;
	struct FKnowledgeBaseEntry;
}

namespace UE::KnowledgeBase::Markdown
{
	/** Outputs one prose entry plus one entry per structured block, cross-linked by parent and stamped with Source. */
	void DocumentToEntries(const FMarkdownDocument& Document, const FString& Source, TArray<FKnowledgeBaseEntry>& OutEntries);

	/** Returns DocumentId plus a slug of the summary, or plus the ordinal when the summary slugs to nothing. Stable under reordering, unlike a positional ordinal alone. */
	FString MakeBlockId(const FString& DocumentId, const FString& Summary, int32 Ordinal);

	/** Returns the value as an info-string attribute can carry it: double quotes and backticks become single quotes, newlines spaces. */
	FString NormalizeAttributeValue(const FString& Value);

	/**
	 * Returns Json without its top-level member keyed exactly "_parent", whatever its value type or position,
	 * cut out of the text so the rest stays byte-identical. Found by scanning rather than parsing: FJsonObject
	 * keys are case-insensitive, so a parse would merge "Name" with "name" and take an author's "_Parent"
	 * along with ours. A body with no such member, or one that does not scan as an object, is returned verbatim.
	 */
	FString StripParentFromJson(const FString& Json);

	/** Returns true when Json parses as a JSON object, the only payload a knowledge block may carry. */
	bool IsJsonObject(const FString& Json);

	/** Returns DesiredId, or DesiredId with the first free "-N" suffix when it is already in InOutUsedIds, and records the result there. */
	FString MakeUniqueId(const FString& DesiredId, TSet<FString, FLocKeySetFuncs>& InOutUsedIds);

	/** Adds Tag unless an identical tag is present. Byte-for-byte, as the index compares tags; TArray::AddUnique would merge "Simulation" into "simulation". */
	void AddTagUnique(TArray<FString>& InOutTags, const FString& Tag);
}
