// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "UObject/NameTypes.h"

namespace UE::KnowledgeBase
{
	/** A tool that uses a base, declared by the provider so a caller knows where a hit goes. Nothing verifies the tool exists. */
	struct FKnowledgeBaseConsumerInfo
	{
		/** Fully qualified tool name as the toolset registry exposes it, e.g. "ControlRigKnowledgeToolset.ControlRigGraphTools.ValidateRigGraph". */
		FString Tool;

		/**
		 * How the tool relates to the base. One of:
		 *   "reads"       -- the tool queries the base itself while it runs.
		 *   "writes"      -- the tool adds to or replaces entries in the base.
		 *   "vocabulary"  -- the tool's input names things by the strings this base publishes, so a caller
		 *                    consults the base before calling the tool; the tool never queries it.
		 */
		FString Access;

		/** One sentence saying what the tool takes from the base, or puts into it. */
		FString Purpose;
	};

	/** One distinct tag in a built base and how many entries carry it. */
	struct FKnowledgeBaseTagCount
	{
		FString Tag;
		int32 NumEntries = 0;
	};

	/** What the registry knows about a base without building it. Agents see this through ListKnowledgeBases. */
	struct FKnowledgeBaseInfo
	{
		FName Alias;
		FString Description;

		/** What the base is built from, e.g. "derived" or "markdown". */
		FString Kind;

		/** Who uses the base, as the provider declared. Empty when nothing in code consumes it. */
		TArray<FKnowledgeBaseConsumerInfo> Consumers;

		bool bWritable = false;
		bool bBuilt = false;

		/** Zero until the base has been built, since building is deferred to the first query. */
		int32 NumEntries = 0;
	};
}
