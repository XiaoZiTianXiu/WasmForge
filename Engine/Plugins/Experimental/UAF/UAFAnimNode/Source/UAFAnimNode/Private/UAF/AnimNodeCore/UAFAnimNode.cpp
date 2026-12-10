// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "ObjectTrace.h"

namespace UE::UAF
{
	FUAFAnimNode::~FUAFAnimNode()
	{
#if DO_CHECK
		checkf(bIsInitialized, TEXT("Attempting to destroy an anim node that was not initialized. Did you forget to call InitializeAs?"));
#endif

		// BeginDestroy detached our children. Any child left here means that the contract was broken (e.g. an
		// override did not call the base implementation). The destruction queue raises an ensure when we release
		// them below.
		// This is a safety net: we detach them anyway so that they don't point to us once we are gone.
		for (const FUAFAnimNodePtr& Child : Children)
		{
			if (Child)
			{
				Child->ClearParent();
			}
		}

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		if (ClusterHandle.IsOwner())
		{
			FUAFAnimNodeCluster::ReleaseCluster(*this);
		}
#endif

		if (bHasAddReferencedObjects)
		{
			FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
			checkf(UpdateContext != nullptr, TEXT("Attempting to destroy an anim node without a live update context is not allowed."));

			UpdateContext->GetGCReferences().UnregisterWithGC(this);
		}

#if UAF_TRACE_ENABLED
		if (FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS())
		{
			TRACE_INSTANCE_LIFETIME_END(UpdateContext->GetHostObject(), DebugInstanceId);
		}
#endif
	}

	void FUAFAnimNode::NetSerialize(FUAFNetArchive& NetAr)
	{
	}

	void FUAFAnimNode::NetCollectDescriptors(FUAFNetArchive& NetAr) const
	{
	}

	void FUAFAnimNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
	{
	}

	void FUAFAnimNode::Reset()
	{
#if DO_CHECK
		checkf(Parent == nullptr, TEXT("Attempting to reset a node that has a parent."));
		checkf(!HasPreUpdated(), TEXT("Attempted to reset a node after PreUpdate has been called. It has already updated and queued its work."));
#endif

		// Detach our children and reset everything
		for (const FUAFAnimNodePtr& Child : Children)
		{
			if (Child)
			{
				Child->ClearParent();
			}
		}
		Children.Reset();

		PreAnimOp = nullptr;
		PostAnimOp = nullptr;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		if (ClusterHandle.IsValid())
		{
			FUAFAnimNodeCluster::RemoveChildren(*this);
			ClusterHandle.Reset();
		}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		{
			FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
			checkf(UpdateContext != nullptr, TEXT("Attempting to reset an anim node without a live update context is not allowed."));
			UpdateContext->InvalidateInterfaceCaches(*this);
		}
#endif
	}

	int32 FUAFAnimNode::AddChild(FUAFAnimNodePtr&& Child)
	{
		checkf(!Child || !Children.Contains(Child), TEXT("Attempting to add a duplicate child entry."));

		if (Child)
		{
			checkf(Child->Parent == nullptr, TEXT("Attempting to add a child that already has a parent."));
			Child->SetParent(this);

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
			if (ClusterHandle.IsValid())
			{
				FUAFAnimNodeCluster::RemoveChildren(*this);
			}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
			{
				FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
				checkf(UpdateContext != nullptr, TEXT("Attempting to add a child without a live update context is not allowed."));
				UpdateContext->InvalidateInterfaceCaches(*this);
			}
#endif
		}

		return Children.Add(MoveTemp(Child));
	}

	int32 FUAFAnimNode::AddChild(const FUAFAnimNodePtr& Child)
	{
		checkf(!Child || !Children.Contains(Child), TEXT("Attempting to add a duplicate child entry."));

		if (Child)
		{
			checkf(Child->Parent == nullptr, TEXT("Attempting to add a child that already has a parent."));
			Child->SetParent(this);

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
			if (ClusterHandle.IsValid())
			{
				FUAFAnimNodeCluster::RemoveChildren(*this);
			}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
			{
				FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
				checkf(UpdateContext != nullptr, TEXT("Attempting to add a child without a live update context is not allowed."));
				UpdateContext->InvalidateInterfaceCaches(*this);
			}
#endif
		}

		return Children.Add(Child);
	}

	bool FUAFAnimNode::RemoveChild(const FUAFAnimNodePtr& Child)
	{
#if DO_CHECK
		checkf(!HasPreUpdated(), TEXT("Attempted to remove a child after PreUpdate has been called. Its children have already updated and queued their work."));
#endif

		if (!Child)
		{
			// Cannot remove unknown child
			return false;
		}

		if (Child->Parent != this)
		{
			// Attempting to remove an unknown child
			return false;
		}

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		if (ClusterHandle.IsValid())
		{
			FUAFAnimNodeCluster::RemoveChildren(*this);
		}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		{
			FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
			checkf(UpdateContext != nullptr, TEXT("Attempting to remove a child without a live update context is not allowed."));
			UpdateContext->InvalidateInterfaceCaches(*this);
		}
#endif

		const int32 ChildIndex = Children.IndexOfByKey(Child);
		check(ChildIndex != INDEX_NONE);

		Child->ClearParent();

		Children.RemoveAt(ChildIndex, EAllowShrinking::No);
		return true;
	}

	void FUAFAnimNode::RemoveChildAt(int32 ChildIndex)
	{
#if DO_CHECK
		checkf(!HasPreUpdated(), TEXT("Attempted to remove a child after PreUpdate has been called. Its children have already updated and queued their work."));
#endif

		if (FUAFAnimNodePtr& Child = Children[ChildIndex])
		{
			Child->ClearParent();

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
			if (ClusterHandle.IsValid())
			{
				FUAFAnimNodeCluster::RemoveChildren(*this);
			}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
			{
				FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
				checkf(UpdateContext != nullptr, TEXT("Attempting to remove a child without a live update context is not allowed."));
				UpdateContext->InvalidateInterfaceCaches(*this);
			}
#endif
		}

		Children.RemoveAt(ChildIndex, EAllowShrinking::No);
	}

	void FUAFAnimNode::SetChildAt(int32 ChildIndex, const FUAFAnimNodePtr& Child)
	{
		checkf(!Child || !Children.Contains(Child), TEXT("Attempting to add a duplicate child entry."));

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS || UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		bool bTopologyChanged = false;
#endif

		if (FUAFAnimNodePtr& PrevChild = Children[ChildIndex])
		{
#if DO_CHECK
			checkf(!HasPreUpdated(), TEXT("Attempted to replace a child after PreUpdate has been called. Its children have already updated and queued their work."));
#endif

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS || UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
			bTopologyChanged = true;
#endif

			PrevChild->ClearParent();
		}

		if (Child)
		{
			checkf(Child->Parent == nullptr, TEXT("Attempting to add a child that already has a parent."));
			Child->SetParent(this);

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS || UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
			bTopologyChanged = true;
#endif
		}

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		if (bTopologyChanged && ClusterHandle.IsValid())
		{
			FUAFAnimNodeCluster::RemoveChildren(*this);
		}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		if (bTopologyChanged)
		{
			FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
			checkf(UpdateContext != nullptr, TEXT("Attempting to replace a child without a live update context is not allowed."));
			UpdateContext->InvalidateInterfaceCaches(*this);
		}
#endif

		Children[ChildIndex] = Child;
	}

	bool FUAFAnimNode::ReplaceChildren(TConstArrayView<FUAFAnimNodePtr> NewChildren)
	{
		const int32 NumOldChildren = Children.Num();
		const int32 NumNewChildren = NewChildren.Num();

#if DO_CHECK
		checkf(!HasPreUpdated(), TEXT("Attempted to replace children after PreUpdate has been called. Its children have already updated and queued their work."));

		for (int32 ChildIndex = 0; ChildIndex < NumNewChildren; ++ChildIndex)
		{
			const FUAFAnimNodePtr& NewChild = NewChildren[ChildIndex];
			if (!NewChild)
			{
				continue;
			}

			// Children we already own are allowed since we re-attach them below, children owned by another node are not
			checkf(NewChild->Parent == nullptr || NewChild->Parent == this, TEXT("Attempting to add a child that already has a parent."));

			for (int32 OtherChildIndex = ChildIndex + 1; OtherChildIndex < NumNewChildren; ++OtherChildIndex)
			{
				checkf(NewChildren[OtherChildIndex].GetReference() != NewChild.GetReference(), TEXT("Attempting to add a duplicate child entry."));
			}
		}
#endif

		// When nothing changed we skip the topology update entirely, this is what allows nodes that
		// re-submit the same children every update to keep their caches warm
		// The order matters as it drives the traversal order, a permutation is a topology change
		if (NumOldChildren == NumNewChildren)
		{
			bool bIsIdentical = true;
			for (int32 ChildIndex = 0; ChildIndex < NumNewChildren; ++ChildIndex)
			{
				if (Children[ChildIndex].GetReference() != NewChildren[ChildIndex].GetReference())
				{
					bIsIdentical = false;
					break;
				}
			}

			if (bIsIdentical)
			{
				return false;
			}
		}

		// A single topology update covers every child we add and remove below

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		if (ClusterHandle.IsValid())
		{
			FUAFAnimNodeCluster::RemoveChildren(*this);
		}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		{
			FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
			checkf(UpdateContext != nullptr, TEXT("Attempting to replace children without a live update context is not allowed."));
			UpdateContext->InvalidateInterfaceCaches(*this);
		}
#endif

		// Detach every child we currently hold, the ones the new list keeps are re-attached below
		// Clearing then setting the same pointer is cheaper than searching the new list for each child,
		// and nothing observes the parent between the two loops
		for (const FUAFAnimNodePtr& Child : Children)
		{
			if (Child)
			{
				Child->ClearParent();
			}
		}

		// Overwrite the entries we can in place to avoid releasing and re-acquiring a reference on the children we keep
		const int32 NumCommonChildren = FMath::Min(NumOldChildren, NumNewChildren);
		for (int32 ChildIndex = 0; ChildIndex < NumCommonChildren; ++ChildIndex)
		{
			Children[ChildIndex] = NewChildren[ChildIndex];
		}

		// Grow or shrink the list to match, we never shrink the allocation so that it can be re-used
		if (NumNewChildren > NumOldChildren)
		{
			Children.Append(NewChildren.GetData() + NumCommonChildren, NumNewChildren - NumCommonChildren);
		}
		else if (NumNewChildren < NumOldChildren)
		{
			Children.SetNum(NumNewChildren, EAllowShrinking::No);
		}

		for (const FUAFAnimNodePtr& Child : Children)
		{
			if (Child)
			{
				Child->SetParent(this);
			}
		}

		return true;
	}

	void FUAFAnimNode::ResetChildren()
	{
#if DO_CHECK
		checkf(!HasPreUpdated(), TEXT("Attempted to reset a node after PreUpdate has been called. It has already updated and queued its work."));
#endif

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		if (ClusterHandle.IsValid())
		{
			FUAFAnimNodeCluster::RemoveChildren(*this);
		}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		{
			FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
			checkf(UpdateContext != nullptr, TEXT("Attempting to reset children without a live update context is not allowed."));
			UpdateContext->InvalidateInterfaceCaches(*this);
		}
#endif

		// Detach our children and reset
		for (const FUAFAnimNodePtr& Child : Children)
		{
			if (Child)
			{
				Child->ClearParent();
			}
		}
		Children.Reset();
	}

	void* FUAFAnimNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		const int32 NumChildren = Children.Num();

		// Append our children in bulk in reverse order so that they are traversed in the order added
		int32 AppendIndex = VisitorStack.AddUninitialized(NumChildren);
		for (int32 ChildIndex = NumChildren - 1; ChildIndex >= 0; --ChildIndex)
		{
			VisitorStack[AppendIndex++] = Children[ChildIndex];
		}

		return nullptr;
	}

	void FUAFAnimNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		// Don't inline to ensure that we have a unique branch target for derived types that don't override this
	}

	void FUAFAnimNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		// Don't inline to ensure that we have a unique branch target for derived types that don't override this
	}

	void FUAFAnimNode::BeginDestroy(FUAFAnimGraphUpdateContext& Context)
	{
#if DO_CHECK
		bHasCalledBaseBeginDestroy = true;
#endif

		const int32 NumChildren = Children.Num();
		for (int32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
		{
			// Children we held the last reference to are queued above us and destroyed first
			// We clear the slots instead of removing them since some nodes index their reserved slots without a
			// bounds check (e.g. a modifier's child) and can still be reached until we are destroyed
			if (Children[ChildIndex])
			{
				SetChildAt(ChildIndex, nullptr);
			}
		}
	}

#if DO_CHECK
	uint32 FUAFAnimNode::ValidateAnimOps(uint32 NumAnimOpInputs)
	{
		// PreAnimOps don't produce or consume any inputs, they are meant to be used for bookkeeping
			// and managing non-evaluation stacks (e.g. play rate stack)
		if (PreAnimOp != nullptr)
		{
			const TArray<const FUAFAnimOp*> AnimOps = FlattenAnimOps(PreAnimOp);
			for (const FUAFAnimOp* AnimOp : AnimOps)
			{
				ensureMsgf(AnimOp->GetNumInputs() == 0, TEXT("A PreAnimOp cannot consume any inputs."));
				ensureMsgf(AnimOp->GetNumOutputs() == 0, TEXT("A PreAnimOp cannot produce any outputs."));

				// A list does not jump, so a skip in it would let the AnimOps it should cover run
				ensureMsgf(AnimOp == PreAnimOp || !AnimOp->IsSkipAnimOp(), TEXT("A skip AnimOp can be a PreAnimOp or a PostAnimOp, but it cannot be part of a list AnimOp. Its count is a number of top-level AnimOps."));
			}
		}

		// PostAnimOps can produce and consume inputs on the evaluation stack
		if (PostAnimOp != nullptr)
		{
			const TArray<const FUAFAnimOp*> AnimOps = FlattenAnimOps(PostAnimOp);
			for (const FUAFAnimOp* AnimOp : AnimOps)
			{
				// A list does not jump, so a skip in it would let the AnimOps it should cover run
				ensureMsgf(AnimOp == PostAnimOp || !AnimOp->IsSkipAnimOp(), TEXT("A skip AnimOp can be a PreAnimOp or a PostAnimOp, but it cannot be part of a list AnimOp. Its count is a number of top-level AnimOps."));

				// Consume our inputs
				if (ensureMsgf(NumAnimOpInputs >= AnimOp->GetNumInputs(), TEXT("Not enough inputs for this AnimOp to consume.")))
				{
					NumAnimOpInputs -= AnimOp->GetNumInputs();

					// Produce our outputs
					NumAnimOpInputs += AnimOp->GetNumOutputs();
				}
			}
		}
		else
		{
			// Find how many children are valid
			uint32 NumLiveChildren = 0;
			for (const FUAFAnimNodePtr& Child : Children)
			{
				if (Child)
				{
					NumLiveChildren++;
				}
			}

			// If a node doesn't have a PostAnimOp, it must have a single child as it acts as a pass-through
			ensureMsgf(NumLiveChildren != 0, TEXT("Leaf nodes without children must have a PostAnimOp to produce an output."));
			ensureMsgf(NumLiveChildren == 1, TEXT("Nodes with multiple children must have a PostAnimOp to combine their outputs."));
		}

		return NumAnimOpInputs;
	}
#endif

	void FUAFAnimNode::QueueForDestruction()
	{
		FUAFAnimGraphUpdateContext* UpdateContext = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
		checkf(UpdateContext != nullptr, TEXT("Attempting to destroy an anim node without a live update context is not allowed."));

#if DO_CHECK
		checkf(!HasPreUpdated() || !HasUpdatedOnce(), TEXT("Attempted to destroy an anim node after PreUpdate has been called. It has already updated and queued its work."));
		bIsPendingDestroy = true;
#endif

		// We queue ourself for destruction to avoid recursive tear down
		UpdateContext->QueueForDestruction(this);
	}

	bool FUAFAnimNode::ConditionalBeginDestroy(FUAFAnimGraphUpdateContext& Context)
	{
		if (bHasBegunDestroy)
		{
			return false;
		}

		// Set the flag first, releasing our children must not lead back here
		bHasBegunDestroy = true;
		BeginDestroy(Context);

#if DO_CHECK
		// Without the base implementation our children stay attached and outlive us
		checkf(bHasCalledBaseBeginDestroy, TEXT("An anim node BeginDestroy override did not call the base implementation."));
#endif

		return true;
	}

	void* FUAFAnimNode::FindInterfaceImpl(FUAFAnimNodeInterfaceId Id, EUAFAnimNodeSearchMode SearchMode)
	{
		FUAFAnimNodeVisitorStack VisitorStack;
		VisitorStack.Add(this);

		while (!VisitorStack.IsEmpty())
		{
			FUAFAnimNode* AnimNode = VisitorStack.Pop(EAllowShrinking::No);
			if (AnimNode == nullptr) [[unlikely]]
			{
				// Skip null entries
				continue;
			}

			if (void* Result = AnimNode->GetInterface(Id, VisitorStack))
			{
				return Result;
			}

			if (SearchMode == EUAFAnimNodeSearchMode::StopAtNonModifier && !AnimNode->bIsModifier)
			{
				// We've encountered a node that isn't a modifier, stop searching
				break;
			}
		}

		// Interface not found
		return nullptr;
	}

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	void* FUAFAnimNode::FindInterfaceImpl(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeInterfaceCache& Cache, EUAFAnimNodeSearchMode SearchMode)
	{
		if (!Cache.bIsRegistered)
		{
			UE_LOGF(LogAnimation, Warning, "Cannot use an anim node interface cache that hasn't been registered.");
			return FindInterfaceImpl(Id, SearchMode);
		}

		uint64 NewBloomFilter = 0;
		void* InterfaceResult = nullptr;

		FUAFAnimNodeVisitorStack VisitorStack;
		VisitorStack.Add(this);

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
		Cache.TraversedNodes.Reset();
#endif

		while (!VisitorStack.IsEmpty())
		{
			FUAFAnimNode* AnimNode = VisitorStack.Pop(EAllowShrinking::No);
			if (AnimNode == nullptr) [[unlikely]]
			{
				// Skip null entries
				continue;
			}

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
			Cache.TraversedNodes.Add(AnimNode);
#endif

			if (void* Result = AnimNode->GetInterface(Id, VisitorStack))
			{
				// Found our interface
				InterfaceResult = Result;
				break;
			}

			if (SearchMode == EUAFAnimNodeSearchMode::StopAtNonModifier && !AnimNode->IsModifier())
			{
				// We've encountered a node that isn't a modifier, stop searching
				break;
			}

			// TODO: Use topology rate of change property like cluster
			if (!AnimNode->IsModifier())
			{
				// Anim nodes that don't have a fixed topology can invalidate our cached interface
				const uint64 Fingerprint = FUAFAnimNodeInterfaceCache::MakeFingerprint(*AnimNode);

				// Add this node to our Bloom Filter
				NewBloomFilter |= Fingerprint;
			}
		}

		// Cache whatever we found (could be nullptr)
		Cache.TargetNode = this;
		Cache.TraversalPathBloomFilter = NewBloomFilter;
		Cache.InterfacePtr = InterfaceResult;

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
		Cache.InterfaceId = Id;
		Cache.SearchMode = SearchMode;
#endif

		return InterfaceResult;
	}

	void FUAFAnimNode::RegisterInterfaceCache(FUAFAnimNodeInterfaceCache& Cache)
	{
#if DO_CHECK
		checkf(!HasUpdatedOnce(), TEXT("Register(..) can only be called during node construction."));
		checkf(!Cache.bIsRegistered, TEXT("Interface cache is already registered."));
#endif

		Cache.NextCachedInterface = FirstInterfaceCache;
		Cache.bIsRegistered = true;
		FirstInterfaceCache = &Cache;
	}

	void FUAFAnimNode::UnregisterInterfaceCache(FUAFAnimNodeInterfaceCache& Cache)
	{
		checkf(Cache.bIsRegistered, TEXT("Interface cache is not registered."));

		FUAFAnimNodeInterfaceCache** RegistedCachePtrPtr = &FirstInterfaceCache;
		FUAFAnimNodeInterfaceCache* RegistedCachePtr = FirstInterfaceCache;

		while (RegistedCachePtr != nullptr)
		{
			if (RegistedCachePtr == &Cache)
			{
				break;
			}

			RegistedCachePtrPtr = &RegistedCachePtr->NextCachedInterface;
			RegistedCachePtr = RegistedCachePtr->NextCachedInterface;
		}

		checkf(RegistedCachePtr != nullptr, TEXT("Cannot unregister a interface cache not registered to this node."));
		*RegistedCachePtrPtr = RegistedCachePtr->NextCachedInterface;
		Cache.bIsRegistered = false;
	}

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
	void FUAFAnimNode::ValidateInterfaceCaches() const
	{
		FUAFAnimNodeInterfaceCache* Cache = FirstInterfaceCache;
		while (Cache != nullptr)
		{
			checkf(Cache->InterfacePtr == Cache->TargetNode->FindInterfaceImpl(Cache->InterfaceId, Cache->SearchMode), TEXT("Interface query no longer points to the correct value; it should have been invalidated."));

			Cache = Cache->NextCachedInterface;
		}
	}
#endif
#endif

#if UAF_TRACE_ENABLED
	FString FUAFAnimNode::GetDebugName() const
	{
		static const FString Name("Anim Node");
		return Name;
	}

	UStruct* FUAFAnimNode::GetDebugStruct() const
	{
		return FUAFAnimNodeDesc::StaticStruct();
	}

	uint64 FUAFAnimNode::GetDebugInstanceId() const
	{
		// Lazily allocate on first access
		if (DebugInstanceId == 0)
		{
			DebugInstanceId = FObjectTrace::AllocateInstanceId();
		}
		return DebugInstanceId;
	}
#endif
}
