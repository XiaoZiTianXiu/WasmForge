// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"

namespace UE::UAF
{
	FUAFAnimNodeReferenceCollector::~FUAFAnimNodeReferenceCollector()
	{
		checkf(AnimNodes.IsEmpty(), TEXT("Destroying reference collector while it still holds references"));
	}

	void FUAFAnimNodeReferenceCollector::RegisterWithGC(FUAFAnimNode* AnimNode, bool bReplace, AddReferencedObjectsFn GCFn)
	{
		checkf(AnimNode, TEXT("Cannot register a null anim node"));
		checkf(GCFn, TEXT("Cannot register a null GC function"));

		if (bReplace)
		{
			// if the node has already been registered by a parent class, find that entry and replace the function pointer
			FEntry* Entry = AnimNodes.FindByPredicate([AnimNode](const FEntry& Entry) { return Entry.AnimNode == AnimNode;  });
			if (ensure(Entry))
			{
				Entry->GCFn = GCFn;
			}
			else
			{
				AnimNodes.Add(FEntry{ AnimNode, GCFn });
			}
		}
		else
		{
			checkf(!AnimNodes.ContainsByPredicate([AnimNode](const FEntry& Entry) { return Entry.AnimNode == AnimNode;  }), TEXT("Cannot register the same anim node twice"));
			AnimNodes.Add(FEntry{ AnimNode, GCFn });
		}
		
	}

	void FUAFAnimNodeReferenceCollector::UnregisterWithGC(FUAFAnimNode* AnimNode)
	{
		const int32 NodeIndex = AnimNodes.IndexOfByPredicate([AnimNode](const FEntry& Entry) { return Entry.AnimNode == AnimNode;  });
		checkf(NodeIndex != INDEX_NONE, TEXT("Cannot unregister an unknown anim node"));

		AnimNodes.RemoveAtSwap(NodeIndex, EAllowShrinking::No);
	}

	void FUAFAnimNodeReferenceCollector::AddReferencedObjects(FReferenceCollector& Collector)
	{
		for (const FEntry& Entry : AnimNodes)
		{
			(*Entry.GCFn)(Entry.AnimNode, Collector);
		}
	}

	FString FUAFAnimNodeReferenceCollector::GetReferencerName() const
	{
		return TEXT("UAF Anim Node Reference Collector");
	}
}
