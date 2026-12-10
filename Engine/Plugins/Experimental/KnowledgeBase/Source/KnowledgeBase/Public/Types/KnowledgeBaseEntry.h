// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"

namespace UE::KnowledgeBase
{
	/** A single row of knowledge. Both provider kinds emit these; the query path returns them unchanged. */
	struct FKnowledgeBaseEntry
	{
		/** Stable and case-sensitive within a base. A colliding id is suffixed, never dropped. */
		FString Id;

		/** One line, ranked and returned in result lists. */
		FString Summary;

		/** Arbitrary JSON payload. For a markdown block this is the block's JSON verbatim plus a "_parent" member. */
		FString Body;

		/** Where the entry came from. A markdown provider reports the file path relative to its root; empty for entries with no origin. */
		FString Source;

		/** Containing entry, or empty for top-level entries. */
		FString Parent;

		TArray<FString> Tags;
	};
}
