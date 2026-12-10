// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

#include "ObjectTrace.h"
#include "Graph/AnimNext_LODPose.h"
#include "Misc/MemStack.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeCluster.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFSkipAnimOp.h"
#include "UAF/ValueRuntime/InteropUtils.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "UAFAssetInstance.h"

#ifdef _MSC_VER
	#pragma warning (push)
	#pragma warning (disable : 4146) // unary minus operator applied to unsigned type, result still unsigned
#endif

namespace UE::UAF
{
	namespace Private
	{
		enum class EUAFUpdateStep : uint8
		{
			PreUpdate,
			PostUpdate,
		};

		// Represents a node during the traversal
		struct FUAFUpdateNodeEntry
		{
			// The node represented by this entry
			FUAFAnimNode* Node = nullptr;

			// Which update step we desire next
			// TODO: We could pack 1 bit in the LSB of our Node pointer for this and avoid the padding
			EUAFUpdateStep DesiredStep = EUAFUpdateStep::PreUpdate;

			// Previous entry below us in the nodes pending stack
			FUAFUpdateNodeEntry* PrevStackEntry;

			// The stack frame used by this node, assigned when it begins its PreUpdate
			FUAFStackFrame Frame;

			// Child edge weight, to be pushed onto the node weight stack
			float ChildEdgeWeight = 1.0f;

			// Flag to indicate we need to push onto node total weight stack. Only occurs once per weighted edge branch.
			bool bNeedPushChildEdgeWeight = false;

			FUAFUpdateNodeEntry(FUAFAnimNode* Node, EUAFUpdateStep DesiredStep, FUAFUpdateNodeEntry* PrevStackEntry);
		};

		FUAFUpdateNodeEntry::FUAFUpdateNodeEntry(FUAFAnimNode* InNode, EUAFUpdateStep InDesiredStep, FUAFUpdateNodeEntry* InPrevStackEntry)
			: Node(InNode)
			, DesiredStep(InDesiredStep)
			, PrevStackEntry(InPrevStackEntry)
			, Frame()
		{
		}

		// A thread local pointer to the latest update context
		static thread_local FUAFAnimGraphUpdateContext* GCurrentUpdateContext = nullptr;

#if DO_CHECK
		// Debug counter used to enforce invariants
		static std::atomic<uint32> GCurrentAnimNodeUpdateCounter = 1;

		// Simulates the evaluation stack over the AnimOps that an evaluation runs, and reports a list that consumes a
		// pose that is not there, or that does not leave exactly one pose
		static void EnsureExecutedAnimOpsProduceOnePose(TConstArrayView<FUAFAnimOp*> AnimOps)
		{
			int32 NumPoses = 0;
			bool bHasUnderflow = false;

			ForEachExecutedAnimOp(AnimOps, [&NumPoses, &bHasUnderflow](FUAFAnimOp& AnimOp)
			{
				for (const FUAFAnimOp* FlatAnimOp : FlattenAnimOps(&AnimOp))
				{
					NumPoses -= FlatAnimOp->GetNumInputs();
					bHasUnderflow |= NumPoses < 0;
					NumPoses += FlatAnimOp->GetNumOutputs();
				}
			});

			ensureMsgf(!bHasUnderflow, TEXT("The AnimOps that run consume a pose that is not there. Check the counts of the skip AnimOps."));
			ensureMsgf(NumPoses == 1, TEXT("The AnimOps that run should produce a single output, found: %d. Check the counts of the skip AnimOps."), NumPoses);
		}
#endif
	}

	FUAFAnimGraphUpdateContext::FUAFAnimGraphUpdateContext(UObject* InHostObject, FUAFAssetInstance* InVariablesOwner, FUAFAnimNodeReferenceCollector& InGCReferences, float InDeltaTime)
		: PreviousContext(Private::GCurrentUpdateContext)
		, HostObject(InHostObject)
		, VariablesOwner(InVariablesOwner)
		, DeltaTime(InDeltaTime)
		, UpdateDeltaTime(InDeltaTime)
		, StackAllocator()
		, ContextFrame(StackAllocator.PushFrame())
		, GCReferences(InGCReferences)
	{
		Private::GCurrentUpdateContext = this;

		DeltaTimeStackTop.UpdateDeltaTime = InDeltaTime;

#if DO_CHECK
		UpdateCounter = Private::GCurrentAnimNodeUpdateCounter.fetch_add(1, std::memory_order_relaxed);

		if (UpdateCounter == 0)
		{
			// We wrapped around, skip 0 since it is the default value when nodes are constructed
			UpdateCounter = Private::GCurrentAnimNodeUpdateCounter.fetch_add(1, std::memory_order_relaxed);
		}
#endif
	}

	FUAFAnimGraphUpdateContext::~FUAFAnimGraphUpdateContext()
	{
#if DO_CHECK
		EnsureTraversalStacksAreEmpty();
#endif

		// Destroy any nodes that are pending destruction
		// This happens in two passes to ensure that a node outlives its children. The first time we find a node, we
		// leave it on the stack and call BeginDestroy which detaches its children, queuing them above it. The second
		// time we find it, its children are gone and we can destroy it.
		while (!NodesPendingDestruction.IsEmpty())
		{
			FUAFAnimNode* Node = NodesPendingDestruction.Last();

#if DO_CHECK
			check(Node->bIsPendingDestroy);
#endif

			if (!Node->ConditionalBeginDestroy(*this))
			{
				// We already found this node once, its children are gone
				NodesPendingDestruction.Pop(EAllowShrinking::No);

#if DO_CHECK
				const int32 NumNodesPendingDestruction = NodesPendingDestruction.Num();

				// The node is gone once the ensure below runs, keep what identifies it (a pointer, to avoid allocating)
#if UAF_TRACE_ENABLED
				const UStruct* NodeDebugStruct = Node->GetDebugStruct();
#else
				const UStruct* NodeDebugStruct = nullptr;
#endif
#endif

				delete Node;

#if DO_CHECK
				// Any node queued now was released by the destructor and outlives the node that referenced it
				ensureMsgf(NodesPendingDestruction.Num() == NumNodesPendingDestruction,
					TEXT("An anim node (%ls) released references to other anim nodes in its destructor. Release them in BeginDestroy instead."),
					*GetNameSafe(NodeDebugStruct));
#endif
			}
		}

		StackAllocator.PopFrame(ContextFrame);

		Private::GCurrentUpdateContext = PreviousContext;
	}

	FUAFAnimGraphUpdateContext* FUAFAnimGraphUpdateContext::GetCurrentFromTLS()
	{
		return Private::GCurrentUpdateContext;
	}

	void FUAFAnimGraphUpdateContext::PushPlayRate(float PlayRate)
	{
		// Save our current play rate and push it onto the stack
		PlayRateStackTop.PrevStackEntry = new(StackAllocator) FPlayRateStackEntry(PlayRateStackTop);

#if DO_CHECK
		checkf(CurrentActiveNode == nullptr || CurrentActiveNode->IsPreUpdating(), TEXT("Play rate can only be pushed during PreUpdate or outside of the update traversal."));

		PlayRateStackTop.Owner = CurrentActiveNode;
#endif

		// Combine the current play rate with the new one
		PlayRateStackTop.PlayRate *= PlayRate;

		// Update our delta time based on the new play rate
		DeltaTime = UpdateDeltaTime * PlayRateStackTop.PlayRate;
	}

	void FUAFAnimGraphUpdateContext::PushDeltaTime(float InUpdateDeltaTime)
	{
		// Save our current update delta time and push it onto the stack
		DeltaTimeStackTop.PrevStackEntry = new(StackAllocator) FDeltaTimeStackEntry(DeltaTimeStackTop);

#if DO_CHECK
		checkf(CurrentActiveNode == nullptr || CurrentActiveNode->IsPreUpdating(), TEXT("Delta time can only be pushed during PreUpdate or outside of the update traversal."));

		DeltaTimeStackTop.Owner = CurrentActiveNode;
#endif

		// Replace the update delta time rather than combining with it, the caller is supplying its own clock
		DeltaTimeStackTop.UpdateDeltaTime = InUpdateDeltaTime;
		UpdateDeltaTime = InUpdateDeltaTime;

		// Any play rate scaling in effect still applies on top of the new delta time
		DeltaTime = UpdateDeltaTime * PlayRateStackTop.PlayRate;
	}

	void FUAFAnimGraphUpdateContext::PopDeltaTime()
	{
#if DO_CHECK
		checkf(DeltaTimeStackTop.PrevStackEntry != nullptr, TEXT("Attempting to pop a delta time when none was pushed."));
		checkf(DeltaTimeStackTop.Owner == CurrentActiveNode, TEXT("Attempting to pop a delta time when the active node isn't the one that pushed it."));
		checkf(CurrentActiveNode == nullptr || CurrentActiveNode->IsPostUpdating(), TEXT("Delta time can only be popped during PostUpdate or outside of the update traversal."));
#endif

		// Restore our previous update delta time
		// The memory for our entry will be reclaimed once the stack frame for the node that pushed it is popped
		DeltaTimeStackTop = *DeltaTimeStackTop.PrevStackEntry;
		UpdateDeltaTime = DeltaTimeStackTop.UpdateDeltaTime;

		DeltaTime = UpdateDeltaTime * PlayRateStackTop.PlayRate;
	}

	void FUAFAnimGraphUpdateContext::PopPlayRate()
	{
#if DO_CHECK
		checkf(PlayRateStackTop.PrevStackEntry != nullptr, TEXT("Attempting to pop a play rate when none was pushed."));
		checkf(PlayRateStackTop.Owner == CurrentActiveNode, TEXT("Attempting to pop a play rate when the active node isn't the one that pushed it."));
		checkf(CurrentActiveNode == nullptr || CurrentActiveNode->IsPostUpdating(), TEXT("Play rate can only be popped during PostUpdate or outside of the update traversal."));
#endif

		// Restore our previous play rate
		// The memory for our entry will be reclaimed once the stack frame for the node that pushed it is popped
		PlayRateStackTop = *PlayRateStackTop.PrevStackEntry;

		// Update our delta time based on the new play rate
		DeltaTime = UpdateDeltaTime * PlayRateStackTop.PlayRate;
	}

	void FUAFAnimGraphUpdateContext::PushIsBlendingOut(bool bIsBlendingOut)
	{
		// Save our current blending out state and push it onto the stack
		IsBlendingOutStackTop.PrevStackEntry = new(StackAllocator) FIsBlendingOutStackEntry(IsBlendingOutStackTop);

#if DO_CHECK
		checkf(CurrentActiveNode == nullptr || CurrentActiveNode->IsPreUpdating(), TEXT("The blending out flag can only be pushed during PreUpdate or outside of the update traversal."));

		IsBlendingOutStackTop.Owner = CurrentActiveNode;
#endif

		// The flag is sticky, a sub-hierarchy that blends out cannot blend back in below
		IsBlendingOutStackTop.bIsBlendingOut |= bIsBlendingOut;
	}

	void FUAFAnimGraphUpdateContext::PopIsBlendingOut()
	{
#if DO_CHECK
		checkf(IsBlendingOutStackTop.PrevStackEntry != nullptr, TEXT("Attempting to pop the blending out flag when none was pushed."));
		checkf(IsBlendingOutStackTop.Owner == CurrentActiveNode, TEXT("Attempting to pop the blending out flag when the active node isn't the one that pushed it."));
		checkf(CurrentActiveNode == nullptr || CurrentActiveNode->IsPostUpdating(), TEXT("The blending out flag can only be popped during PostUpdate or outside of the update traversal."));
#endif

		// Restore our previous blending out state
		// The memory for our entry will be reclaimed once the stack frame for the node that pushed it is popped
		IsBlendingOutStackTop = *IsBlendingOutStackTop.PrevStackEntry;
	}

	void FUAFAnimGraphUpdateContext::PushAbsoluteWeight(float TotalWeight)
	{
		// Save the current accumulated weight and push it onto the stack
		WeightStackTop.PrevStackEntry = new(StackAllocator) FWeightStackEntry(WeightStackTop);

#if DO_CHECK
		checkf(CurrentActiveNode == nullptr || CurrentActiveNode->IsPreUpdating(), TEXT("A total weight can only be pushed during PreUpdate or outside of the update traversal."));

		WeightStackTop.Owner = CurrentActiveNode;
#endif

		// Replace the accumulated weight. The descendants multiply their edge weights into this value
		WeightStackTop.Weight = TotalWeight;
	}

	void FUAFAnimGraphUpdateContext::PushRelativeWeight(float ChildWeight)
	{
		// Save the current accumulated weight and push it onto the stack
		WeightStackTop.PrevStackEntry = new(StackAllocator) FWeightStackEntry(WeightStackTop);

#if DO_CHECK
		checkf(CurrentActiveNode == nullptr || CurrentActiveNode->IsPreUpdating(), TEXT("A relative weight can only be pushed during PreUpdate or outside of the update traversal."));

		WeightStackTop.Owner = CurrentActiveNode;
#endif

		// Combine the parent's accumulated weight with this child's blend weight
		WeightStackTop.Weight *= ChildWeight;
	}

	void FUAFAnimGraphUpdateContext::PopWeight()
	{
#if DO_CHECK
		checkf(WeightStackTop.PrevStackEntry != nullptr, TEXT("Attempting to pop a node weight when none was pushed."));
		checkf(WeightStackTop.Owner == CurrentActiveNode, TEXT("Attempting to pop a node weight when the active node isn't the one that pushed it."));
		checkf(CurrentActiveNode == nullptr || CurrentActiveNode->IsPostUpdating(), TEXT("A node weight can only be popped during PostUpdate or outside of the update traversal."));
#endif

		// Restore the parent's accumulated weight
		// The memory for our entry will be reclaimed once the stack frame for the node that pushed it is popped
		WeightStackTop = *WeightStackTop.PrevStackEntry;
	}

	bool FUAFAnimGraphUpdateContext::CanUseAsset(const UObject* Asset) const
	{
		if (Asset == nullptr)
		{
			return true;
		}

		// Each instance is hosted by the instance of the asset that uses it, so the host chain lists every asset in use
		// above the current node
		for (const FUAFAssetInstance* Instance = VariablesOwner; Instance != nullptr; Instance = Instance->GetHost())
		{
			if (Instance->GetAssetObject() == Asset)
			{
				UE_LOGF(LogAnimation, Warning, "'%ls' outputs a null pose because it is already in use higher in the graph. An asset cannot use itself, directly or through other assets.",
					*GetPathNameSafe(Asset));
				return false;
			}
		}

		return true;
	}

	void FUAFAnimGraphUpdateContext::PushVariablesOwner(FUAFAssetInstance* InVariablesOwner)
	{
		check(InVariablesOwner != nullptr);
		VariablesOwnerStack.Push(VariablesOwner);
		VariablesOwner = InVariablesOwner;
	}

	void FUAFAnimGraphUpdateContext::PopVariablesOwner()
	{
		checkf(!VariablesOwnerStack.IsEmpty(), TEXT("Attempting to pop a variables owner when none was pushed."));
		VariablesOwner = VariablesOwnerStack.Pop(EAllowShrinking::No);
	}

	void FUAFAnimGraphUpdateContext::SetTargetPhase(float InTargetPhase)
	{
		ensure(!TargetPhase.IsSet());
		TargetPhase.Set(InTargetPhase);
	}

	void FUAFAnimGraphUpdateContext::ClearTargetPhase()
	{
		ensure(TargetPhase.IsSet());
		TargetPhase.Clear();
	}

	bool FUAFAnimGraphUpdateContext::GetTargetPhase(float& OutTargetPhase) const
	{
		if (TargetPhase.IsSet())
		{
			OutTargetPhase = TargetPhase.Get();
			return true;
		}
		else
		{
			return false;
		}
	}	

	void FUAFAnimGraphUpdateContext::QueueForDestruction(FUAFAnimNode* AnimNode)
	{
		NodesPendingDestruction.Push(AnimNode);
	}

#if DO_CHECK
	void FUAFAnimGraphUpdateContext::EnsureTraversalStacksAreEmpty()
	{
		checkf(PlayRateStackTop.PrevStackEntry == nullptr, TEXT("A play rate was pushed and not popped."));
		checkf(IsBlendingOutStackTop.PrevStackEntry == nullptr, TEXT("The blending out flag was pushed and not popped."));
		checkf(WeightStackTop.PrevStackEntry == nullptr, TEXT("A node weight was pushed and not popped."));
		checkf(DeltaTimeStackTop.PrevStackEntry == nullptr, TEXT("A delta time was pushed and not popped."));
	}

	void FUAFAnimGraphUpdateContext::EnsureTraversalStacksArePopped()
	{
		checkf(PlayRateStackTop.PrevStackEntry == nullptr || PlayRateStackTop.Owner != CurrentActiveNode, TEXT("Currently active node pushed a play rate that it did not pop during its PostUpdate."));
		checkf(IsBlendingOutStackTop.PrevStackEntry == nullptr || IsBlendingOutStackTop.Owner != CurrentActiveNode, TEXT("Currently active node pushed the blending out flag that it did not pop during its PostUpdate."));
		checkf(WeightStackTop.PrevStackEntry == nullptr || WeightStackTop.Owner != CurrentActiveNode, TEXT("Currently active node pushed a weight that it did not pop during its PostUpdate."));
		checkf(DeltaTimeStackTop.PrevStackEntry == nullptr || DeltaTimeStackTop.Owner != CurrentActiveNode, TEXT("Currently active node pushed a delta time that it did not pop during its PostUpdate."));
	}

	bool FUAFAnimGraphUpdateContext::IsNodePreUpdating(FUAFAnimNode* AnimNode)
	{
		return AnimNode->IsPreUpdating();
	}

	bool FUAFAnimGraphUpdateContext::IsNodePostUpdating(FUAFAnimNode* AnimNode)
	{
		return AnimNode->IsPostUpdating();
	}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	void FUAFAnimGraphUpdateContext::InvalidateInterfaceCaches(const FUAFAnimNode& AnimNode)
	{
		const uint64 Fingerprint = FUAFAnimNodeInterfaceCache::MakeFingerprint(AnimNode);

		// Iterate through all the cached interfaces within our current scope
		// TODO: We can trivially test our Bloom Filters using SIMD
		// TODO: We could aggregate Bloom Filters, say build a new filter by grouping them in chunks of 4
		//       If the chunk doesn't match, we know none of the filters within match either
		for (FUAFAnimNodeInterfaceCache* InterfaceCache : InterfaceCaches)
		{
			if (InterfaceCache->MaybeContainsFingerprint(Fingerprint))
			{
#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
				if (!InterfaceCache->Contains(AnimNode))
				{
					UE_LOGF(LogAnimation, Warning, "False positive when invalidating a cached interface query.");
				}
#endif

				// This interface query might have traversed this node, invalidate it just in case
				InterfaceCache->Reset();
			}
#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
			else
			{
				// False negatives should never happen
				checkf(!InterfaceCache->Contains(AnimNode), TEXT("False negative when invalidating a cached interface query."));
				checkf(InterfaceCache->InterfacePtr == InterfaceCache->TargetNode->FindInterfaceImpl(InterfaceCache->InterfaceId, InterfaceCache->SearchMode), TEXT("Interface query no longer points to the correct value; it should have been invalidated here."));
			}
#endif
		}
	}
#endif

	TArray<FUAFAnimOp*> UpdateGraph(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode& RootNode)
	{
		using namespace Private;

		SCOPED_NAMED_EVENT(AnimNode_UpdateGraph, FColor::Orange);

		// Our output AnimOps
		// Reserve some space, we'll have at least one
		TArray<FUAFAnimOp*> AnimOps;
		AnimOps.Reserve(32);

		// Nodes read how many AnimOps we appended through the context, see GetNumAnimOps
		const TArray<FUAFAnimOp*>* PreviousAnimOps = Context.AnimOps;
		Context.AnimOps = &AnimOps;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		// GetNumAnimOps prefers the cluster list, so a nested update must hide the list of an outer cluster traversal
		const TArray<FUAFAnimOp*, TMemStackAllocator<>>* PreviousClusterAnimOps = Context.ClusterAnimOps;
		Context.ClusterAnimOps = nullptr;
#endif

		FUAFStackAllocator& StackAllocator = Context.StackAllocator;

		// Add the graph root to kick start the evaluation process
		FUAFUpdateNodeEntry RootEntry(&RootNode, EUAFUpdateStep::PreUpdate, nullptr);
		FUAFUpdateNodeEntry* NodesPendingUpdateStackTop = &RootEntry;

#if DO_CHECK
		// We simulate the evaluation stack to validate that our AnimOps produce and consume the right amount of inputs
		uint32 NumAnimOpInputs = 0;
#endif

		// Process every node twice: pre-update and post-update
		while (NodesPendingUpdateStackTop != nullptr)
		{
			// Grab the top most entry
			FUAFUpdateNodeEntry* Entry = NodesPendingUpdateStackTop;
			FUAFAnimNode* CurrentNode = Entry->Node;

			// @TODO: CurrentActiveNode needs population for cluster path. Since it is only valid when updatingn having it 
			// stale between non-updating clusters should be fine (So update JIT for use by assigning before node runs update).
			
			// Capture for anything that needs to reach the node being updated (e.g. rig units reading node interfaces)
			Context.CurrentActiveNode = CurrentNode;

			if (Entry->DesiredStep == EUAFUpdateStep::PreUpdate)
			{
#if DO_CHECK
				checkf(CurrentNode->PreUpdateCounter == CurrentNode->PostUpdateCounter, TEXT("Pre/Post update counters mismatch."));
#endif

				// Our node is beginning its update, push a new frame, it'll pop after PostUpdate once it and all its children are done
				// Anything this node allocates can live within its frame (e.g. child entries for traversal, play rate stack, etc)
				Entry->Frame = StackAllocator.PushFrame();

				// Apply this node's blend-edge weight so GetTotalWeight is correct for it and its subtree.
				// Note: Per child edge, so if we have a 100 long chain, then an end branch into two separate 100 long chains. This fires 2x.
				if (Entry->bNeedPushChildEdgeWeight)
				{
					Context.PushRelativeWeight(Entry->ChildEdgeWeight);
				}

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
				// Append our interface caches before we update, that way if we trigger a topology change
				// before we use our cached queries, they'll be invalidated
				Context.NumInterfaceCacheStack.Add(Context.InterfaceCaches.Num());

				if (FUAFAnimNodeInterfaceCache* Cache = CurrentNode->FirstInterfaceCache)
				{
					do
					{
						Context.InterfaceCaches.Add(Cache);

						Cache = Cache->NextCachedInterface;
					} while (Cache != nullptr);
				}

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
				CurrentNode->ValidateInterfaceCaches();
#endif
#endif
				
				// Call PreUpdate before our children have the chance to update
				CurrentNode->PreUpdate(Context);

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
				CurrentNode->ValidateInterfaceCaches();

				for (FUAFAnimNodeInterfaceCache* Cache : Context.InterfaceCaches)
				{
					checkf(Cache->InterfacePtr == Cache->TargetNode->FindInterfaceImpl(Cache->InterfaceId, Cache->SearchMode), TEXT("Interface query no longer points to the correct value; it should have been invalidated."));
				}
#endif

#if DO_CHECK
				CurrentNode->PreUpdateCounter = Context.GetUpdateCounter();
#endif

				// Append the AnimOps that need to execute before those of our children
				// PreAnimOps are uncommon
				if (FUAFAnimOp* AnimOp = CurrentNode->GetPreAnimOp()) [[unlikely]]
				{
					AnimOps.Add(AnimOp);
				}

				// Leave our entry on top of the stack, we'll need to call PostUpdate once the children
				// we'll push on top finish
				Entry->DesiredStep = EUAFUpdateStep::PostUpdate;

				// Append our children in reverse order so that they are visited in the same order they were added
				const TArray<FUAFAnimNodePtr, TInlineAllocator<2>>& Children = CurrentNode->GetChildren();

				const int32 NumChildren = Children.Num();
				for (int32 ChildIndex = NumChildren - 1; ChildIndex >= 0; --ChildIndex)
				{
					const FUAFAnimNodePtr& Child = Children[ChildIndex];
					if (!Child) [[unlikely]]
					{
						// Skip null entries
						continue;
					}

					// Insert our new child on top of the stack
					FUAFUpdateNodeEntry* ChildEntry = new(StackAllocator) FUAFUpdateNodeEntry(Child.GetReference(), EUAFUpdateStep::PreUpdate, NodesPendingUpdateStackTop);

					// Only multi-child blends contribute a per-child weight
					if (NumChildren > 1)
					{
						ChildEntry->ChildEdgeWeight = CurrentNode->GetChildBlendWeight(ChildIndex);
						ChildEntry->bNeedPushChildEdgeWeight = true;
					}

					NodesPendingUpdateStackTop = ChildEntry;
				}

				// Break and continue to the next top-most entry
				// It is either a child ready for its pre-update or our current entry ready for its post-update (leaf)
			}
			else
			{
#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
				CurrentNode->ValidateInterfaceCaches();
#endif

				// We've already visited this node once, time to post-update
				CurrentNode->PostUpdate(Context);
				
				// Trace timeline data as node values if this node implements IUAFAnimNodeTimeline
				UAF_TRACE_TIMELINE_STATE(Context, CurrentNode);
				UAF_TRACE_ANIMNODE(Context, CurrentNode);

				// If we did a push, then pop to balance PreUpdate as the subtree unwinds
				// Pop while the node is still post-updating, PopWeight checks this
				if (Entry->bNeedPushChildEdgeWeight)
				{
					Context.PopWeight();
				}

#if DO_CHECK
				checkf(CurrentNode->ReferenceCount != 0, TEXT("The last reference to this node was removed during the traversal."));
				CurrentNode->PostUpdateCounter = Context.GetUpdateCounter();
				checkf(CurrentNode->PreUpdateCounter == CurrentNode->PostUpdateCounter, TEXT("Pre/Post update counters mismatch."));
				Context.EnsureTraversalStacksArePopped();
				NumAnimOpInputs = CurrentNode->ValidateAnimOps(NumAnimOpInputs);
#endif

				// Append the AnimOps that need to execute after those of our children
				// PostAnimOps are common
				if (FUAFAnimOp* AnimOp = CurrentNode->GetPostAnimOp()) [[likely]]
				{
					AnimOps.Add(AnimOp);
				}

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
				// Trim our interface caches
				const uint32 NumInterfaceCaches = Context.NumInterfaceCacheStack.Pop(EAllowShrinking::No);
				Context.InterfaceCaches.SetNum(NumInterfaceCaches, EAllowShrinking::No);

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
				CurrentNode->ValidateInterfaceCaches();

				for (FUAFAnimNodeInterfaceCache* Cache : Context.InterfaceCaches)
				{
					checkf(Cache->InterfacePtr == Cache->TargetNode->FindInterfaceImpl(Cache->InterfaceId, Cache->SearchMode), TEXT("Interface query no longer points to the correct value; it should have been invalidated."));
				}
#endif
#endif

				// Now that we are done processing this entry, we can pop it
				NodesPendingUpdateStackTop = Entry->PrevStackEntry;

				// This entry and node are no longer used, pop our frame
				StackAllocator.PopFrame(Entry->Frame);

				// Break and continue to the next top-most entry
				// It is either a sibling ready for its post-update or our parent entry ready for its post-update
			}
		}

#if DO_CHECK
		// We've simulated the evaluation stack and the produced/consumed inputs, check that only 1 remains.
		ensureMsgf(NumAnimOpInputs == 1, TEXT("AnimOps should produce a single output, found: %u."), NumAnimOpInputs);

		// The count above covers every AnimOp in the list, the AnimOps that a skip jumps over too. Count again over
		// the AnimOps that an evaluation runs, which proves the skip counts
		Private::EnsureExecutedAnimOpsProduceOnePose(AnimOps);
#endif

		Context.CurrentActiveNode = nullptr;
		Context.AnimOps = PreviousAnimOps;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		Context.ClusterAnimOps = PreviousClusterAnimOps;
#endif

		return AnimOps;
	}

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
	namespace Private
	{
		// Represents an entry during the update traversal
		struct FUAFUpdateTraversalEntry
		{
			union
			{
				// The node represented by this entry
				FUAFAnimNode* Node = nullptr;

				// The cluster represented by this entry
				FUAFAnimNodeCluster* Cluster;
			};

			// Which update step we desire next
			// TODO: We could pack 1 bit in the LSB of our Node pointer for this and avoid the padding
			EUAFUpdateStep DesiredStep = EUAFUpdateStep::PreUpdate;

			// Whether or not this entry is a cluster
			bool bIsCluster = false;

			// These pointers are mutually exclusive
			// An entry is either part of the pending stack, the free list, or neither
			union
			{
				// Next entry in the linked list of free entries
				FUAFUpdateTraversalEntry* NextFreeEntry = nullptr;

				// Previous entry below us in the nodes pending stack
				FUAFUpdateTraversalEntry* PrevStackEntry;
			};

			FUAFUpdateTraversalEntry() = default;
			FUAFUpdateTraversalEntry(FUAFAnimNode* InNode, EUAFUpdateStep InDesiredStep, FUAFUpdateTraversalEntry* InPrevStackEntry = nullptr);
			FUAFUpdateTraversalEntry(FUAFAnimNodeCluster* InCluster, EUAFUpdateStep InDesiredStep, FUAFUpdateTraversalEntry* InPrevStackEntry = nullptr);
		};

		FUAFUpdateTraversalEntry::FUAFUpdateTraversalEntry(FUAFAnimNode* InNode, EUAFUpdateStep InDesiredStep, FUAFUpdateTraversalEntry* InPrevStackEntry)
			: Node(InNode)
			, DesiredStep(InDesiredStep)
			, bIsCluster(false)
			, PrevStackEntry(InPrevStackEntry)
		{
		}

		FUAFUpdateTraversalEntry::FUAFUpdateTraversalEntry(FUAFAnimNodeCluster* InCluster, EUAFUpdateStep InDesiredStep, FUAFUpdateTraversalEntry* InPrevStackEntry)
			: Cluster(InCluster)
			, DesiredStep(InDesiredStep)
			, bIsCluster(true)
			, PrevStackEntry(InPrevStackEntry)
		{
		}

		struct FUAFUpdateTraversalContext
		{
			FMemStack& MemStack;

			FUAFAnimGraphUpdateContext& UpdateContext;

			TArray<FUAFAnimOp*, TMemStackAllocator<>>& AnimOps;

			FUAFUpdateTraversalEntry* FreeEntryList = nullptr;
			FUAFUpdateTraversalEntry* NodesPendingUpdateStackTop = nullptr;

			FUAFUpdateTraversalContext(FMemStack& InMemStack, FUAFAnimGraphUpdateContext& InUpdateContext, TArray<FUAFAnimOp*, TMemStackAllocator<>>& InAnimOps)
				: MemStack(InMemStack)
				, UpdateContext(InUpdateContext)
				, AnimOps(InAnimOps)
			{
			}
		};
	}

	struct FUAFAnimNodeUpdater
	{
		static void TryAppendNodeToCluster(
			Private::FUAFUpdateTraversalContext& TraversalContext,
			FUAFAnimNodeCluster*& PreviousCluster,
			FUAFAnimNode* CurrentNode)
		{
			using namespace Private;

			if (CurrentNode->TopologyChangeRate != EUAFAnimNodeChangeRate::Always)
			{
				// The topology doesn't always update, add our node to a cluster
				FUAFAnimNodeCluster* Cluster;
				if (PreviousCluster != nullptr && !PreviousCluster->bIsFinal)
				{
					// Previous cluster has room
					Cluster = PreviousCluster;

					// Since this is an existing cluster, we'll be visited for PostUpdate through it
					// Pop our entry from the stack
					FUAFUpdateTraversalEntry* NodeEntry = TraversalContext.NodesPendingUpdateStackTop;
					TraversalContext.NodesPendingUpdateStackTop = NodeEntry->PrevStackEntry;

					// This entry is no longer used, add it to the free list
					NodeEntry->NextFreeEntry = TraversalContext.FreeEntryList;
					TraversalContext.FreeEntryList = NodeEntry;
				}
				else
				{
					// Previous cluster doesn't exist, is full, or our parent isn't the previous node
					// Create a new one
					Cluster = new FUAFAnimNodeCluster();
					PreviousCluster = Cluster;

					// Since this is a new cluster, add it as an entry to ensure we get visited for PostUpdate
					// We can re-use the current entry on top of the stack, it is ours
					check(TraversalContext.NodesPendingUpdateStackTop->Node == CurrentNode);
					FUAFUpdateTraversalEntry* ClusterEntry = TraversalContext.NodesPendingUpdateStackTop;
					ClusterEntry->Cluster = Cluster;
					ClusterEntry->bIsCluster = true;

					UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] Creating cluster"), Cluster);
				}

				FUAFAnimNodeCluster::Add(*Cluster, *CurrentNode);
			}
			else
			{
				// Our descendants must not join a cluster above us. That cluster updates after our PostUpdate, so their
				// PostUpdate and their AnimOps would land after ours
				PreviousCluster = nullptr;
			}
		}

		static void AppendSingleNodeChildren(
			Private::FUAFUpdateTraversalContext& TraversalContext,
			FUAFAnimNode* CurrentNode)
		{
			using namespace Private;

			// Append our children in reverse order so that they are visited in the same order they were added
			const TArray<FUAFAnimNodePtr, TInlineAllocator<2>>& Children = CurrentNode->GetChildren();

			const int32 NumChildren = Children.Num();
			for (int32 ChildIndex = NumChildren - 1; ChildIndex >= 0; --ChildIndex)
			{
				const FUAFAnimNodePtr& Child = Children[ChildIndex];
				if (!Child) [[unlikely]]
				{
					// Skip null entries
					continue;
				}

				// Insert our new child on top of the stack
				{
					FUAFUpdateTraversalEntry* ChildEntry;

					// First few append operations are during PreUpdate and we won't have free entries yet
					if (TraversalContext.FreeEntryList != nullptr) [[unlikely]]
					{
						// Grab an entry from the free list
						ChildEntry = TraversalContext.FreeEntryList;
						TraversalContext.FreeEntryList = ChildEntry->NextFreeEntry;
					}
					else
					{
						// Allocate a new entry
						ChildEntry = (FUAFUpdateTraversalEntry*)TraversalContext.MemStack.PushBytes(sizeof(FUAFUpdateTraversalEntry), alignof(FUAFUpdateTraversalEntry));
					}

					ChildEntry->Node = Child.GetReference();
					ChildEntry->bIsCluster = false;
					ChildEntry->DesiredStep = EUAFUpdateStep::PreUpdate;
					ChildEntry->PrevStackEntry = TraversalContext.NodesPendingUpdateStackTop;

					TraversalContext.NodesPendingUpdateStackTop = ChildEntry;
				}
			}
		}

		static void PreUpdateSingleNode(
			Private::FUAFUpdateTraversalContext& TraversalContext,
			FUAFAnimNodeCluster*& PreviousCluster,
			FUAFAnimNode* CurrentNode)
		{
			using namespace Private;
			UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] PreUpdate node (%s)"), CurrentNode, *CurrentNode->GetDebugName());

			FUAFAnimGraphUpdateContext& UpdateContext = TraversalContext.UpdateContext;

#if DO_CHECK
			checkf(CurrentNode->PreUpdateCounter == CurrentNode->PostUpdateCounter, TEXT("Pre/Post update counters mismatch."));
#endif

			UAF_TRACE_ANIMNODE(UpdateContext, CurrentNode);

			// Before we update, try to add our node to a cluster
			TryAppendNodeToCluster(TraversalContext, PreviousCluster, CurrentNode);

			// Call PreUpdate before our children have the chance to update
			CurrentNode->PreUpdate(UpdateContext);

#if DO_CHECK
			CurrentNode->PreUpdateCounter = UpdateContext.GetUpdateCounter();
#endif

			// Append the AnimOps that need to execute before those of our children
			// PreAnimOps are uncommon
			if (FUAFAnimOp* AnimOp = CurrentNode->GetPreAnimOp()) [[unlikely]]
			{
				TraversalContext.AnimOps.Add(AnimOp);
			}

			AppendSingleNodeChildren(TraversalContext, CurrentNode);

			// Break and continue to the next top-most entry
			// It is either a child ready for its pre-update or our current entry ready for its post-update (leaf)
		}

		static void TryAppendClusterNodeChildren(
			Private::FUAFUpdateTraversalContext& TraversalContext,
			FUAFAnimNodeCluster* CurrentCluster,
			FUAFAnimNode* AnimNode)
		{
			using namespace Private;

			const TArray<FUAFAnimNodePtr, TInlineAllocator<2>>& Children = AnimNode->GetChildren();

			// Append our children in reverse order so that they are visited in the same order they were added
			const int32 NumChildren = Children.Num();
			for (int32 ChildIndex = NumChildren - 1; ChildIndex >= 0; --ChildIndex)
			{
				const FUAFAnimNodePtr& Child = Children[ChildIndex];
				if (!Child) [[unlikely]]
				{
					// Skip null entries
					continue;
				}

				FUAFAnimNodeCluster* ChildCluster = Child->ClusterHandle.GetCluster();
				if (ChildCluster == CurrentCluster)
				{
					// This child belongs within the same cluster as its parent, no need to queue it
					continue;
				}

				// Insert our new child on top of the stack
				{
					FUAFUpdateTraversalEntry* ChildEntry;

					// First few append operations are during PreUpdate and we won't have free entries yet
					if (TraversalContext.FreeEntryList != nullptr) [[unlikely]]
					{
						// Grab an entry from the free list
						ChildEntry = TraversalContext.FreeEntryList;
						TraversalContext.FreeEntryList = ChildEntry->NextFreeEntry;
					}
					else
					{
						// Allocate a new entry
						ChildEntry = (FUAFUpdateTraversalEntry*)TraversalContext.MemStack.PushBytes(sizeof(FUAFUpdateTraversalEntry), alignof(FUAFUpdateTraversalEntry));
					}

					if (ChildCluster != nullptr)
					{
						ChildEntry->Cluster = ChildCluster;
						ChildEntry->bIsCluster = true;
					}
					else
					{
						ChildEntry->Node = Child.GetReference();
						ChildEntry->bIsCluster = false;
					}

					ChildEntry->DesiredStep = EUAFUpdateStep::PreUpdate;
					ChildEntry->PrevStackEntry = TraversalContext.NodesPendingUpdateStackTop;

					TraversalContext.NodesPendingUpdateStackTop = ChildEntry;
				}
			}
		}

		static void PreUpdateCluster(
			Private::FUAFUpdateTraversalContext& TraversalContext,
			FUAFAnimNodeCluster* Cluster)
		{
			using namespace Private;
			UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] PreUpdate cluster"), Cluster);

			FUAFAnimGraphUpdateContext& UpdateContext = TraversalContext.UpdateContext;

			// This will cache miss, we cannot hide it
			uint32 NumNodes = Cluster->NumNodes;

			// Prefetch 64 bytes ahead in the cluster
			// The first cache line contains the metadata and a few node pointers, the next cache
			// live will cover most of the remaining node pointers
			FPlatformMisc::Prefetch(Cluster, 64);

			{
				// Call PreUpdate on each node except the last
				uint32 NodeIndex = 0;

				// Don't cache the NumNodes as topology can change during the update and our cluster
				// could be updated (nodes could be evicted)
				while (NodeIndex + 1 < NumNodes)
				{
					// Prefetch the next node
					FPlatformMisc::Prefetch(Cluster->Nodes[NodeIndex + 1]);
					FPlatformMisc::Prefetch(Cluster->Nodes[NodeIndex + 1], 64);

					FUAFAnimNode* AnimNode = Cluster->Nodes[NodeIndex];

#if DO_CHECK
					checkf(AnimNode->PreUpdateCounter == AnimNode->PostUpdateCounter, TEXT("Pre/Post update counters mismatch."));
#endif

					UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] PreUpdate cluster node [0x%p] (%s)"), Cluster, AnimNode, *AnimNode->GetDebugName());
					UAF_TRACE_ANIMNODE(UpdateContext, AnimNode);

					// Call PreUpdate before our children have the chance to update
					AnimNode->PreUpdate(UpdateContext);

#if DO_CHECK
					AnimNode->PreUpdateCounter = UpdateContext.GetUpdateCounter();
#endif

					// Move to the next node and refresh our count as it might have changed if nodes were evicted
					NodeIndex++;
					NumNodes = Cluster->NumNodes;
				}

				// Call PreUpdate on the last node if we haven't updated it above (it could have evicted nodes)
				if (NodeIndex < NumNodes)
				{
					FUAFAnimNode* AnimNode = Cluster->Nodes[NodeIndex];

#if DO_CHECK
					checkf(AnimNode->PreUpdateCounter == AnimNode->PostUpdateCounter, TEXT("Pre/Post update counters mismatch."));
#endif

					UAF_TRACE_ANIMNODE(UpdateContext, AnimNode);

					// Call PreUpdate before our children have the chance to update
					AnimNode->PreUpdate(UpdateContext);

#if DO_CHECK
					AnimNode->PreUpdateCounter = UpdateContext.GetUpdateCounter();
#endif

					// No need to refresh NumNodes since the last node of the cluster has nothing to evict
				}
			}

			// Prefetch our PreAnimOp pointers while we append children
			FPlatformMisc::Prefetch(&Cluster->AnimOps[FUAFAnimNodeCluster::PRE_ANIM_OP_INDEX][0]);
			FPlatformMisc::Prefetch(&Cluster->AnimOps[FUAFAnimNodeCluster::PRE_ANIM_OP_INDEX][0], 64);

			const uint32 LastNodeIndex = NumNodes - 1;

			// Push the children of each node with more than 2 children, except the last node
			const uint16 ExcessMask = ~(1 << LastNodeIndex);
			uint32 HasMultipleChildren = ExcessMask & Cluster->HasMultipleChildren;
			while (HasMultipleChildren != 0)
			{
				const uint32 LowestSetBit = HasMultipleChildren & -HasMultipleChildren;
				const uint32 NodeIndex = FMath::CountTrailingZeros(HasMultipleChildren);

				// Mask out the bit we just consumed
				HasMultipleChildren ^= LowestSetBit;

				FUAFAnimNode* AnimNode = Cluster->Nodes[NodeIndex];
				TryAppendClusterNodeChildren(TraversalContext, Cluster, AnimNode);
			}

			// Push the children of our last node
			{
				FUAFAnimNode* AnimNode = Cluster->Nodes[LastNodeIndex];
				TryAppendClusterNodeChildren(TraversalContext, Cluster, AnimNode);
			}

			// Prefetch the top most entry, we'll visit it next
			FPlatformMisc::Prefetch(TraversalContext.NodesPendingUpdateStackTop->Node);

			// Append our PreAnimOps
			TraversalContext.AnimOps.Append(&Cluster->AnimOps[FUAFAnimNodeCluster::PRE_ANIM_OP_INDEX][0], Cluster->NumAnimOps[FUAFAnimNodeCluster::PRE_ANIM_OP_INDEX]);
		}

		static void PostUpdateSingleNode(
			Private::FUAFUpdateTraversalContext& TraversalContext,
			FUAFAnimNode* CurrentNode)
		{
			UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] PostUpdate node (%s)"), CurrentNode, *CurrentNode->GetDebugName());

			// We've already visited this node once, time to post-update
			CurrentNode->PostUpdate(TraversalContext.UpdateContext);

#if DO_CHECK
			checkf(CurrentNode->ReferenceCount != 0, TEXT("The last reference to this node was removed during the traversal."));
			CurrentNode->PostUpdateCounter = TraversalContext.UpdateContext.GetUpdateCounter();
			checkf(CurrentNode->PreUpdateCounter == CurrentNode->PostUpdateCounter, TEXT("Pre/Post update counters mismatch."));
#endif

			// Append the AnimOps that need to execute after those of our children
			// PostAnimOps are common
			if (FUAFAnimOp* AnimOp = CurrentNode->GetPostAnimOp()) [[likely]]
			{
				TraversalContext.AnimOps.Add(AnimOp);
			}
#if DO_CHECK
			else
			{
				checkf(CurrentNode->GetNumChildren() != 0, TEXT("Leaf nodes without children must have a PostAnimOp to produce an output."));
			}
#endif
		}

		static void PostUpdateCluster(
			Private::FUAFUpdateTraversalContext& TraversalContext,
			FUAFAnimNodeCluster* Cluster)
		{
			using namespace Private;
			UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] PostUpdate cluster"), Cluster);

			// Prefetch our PostAnimOp pointers
			FPlatformMisc::Prefetch(&Cluster->AnimOps[FUAFAnimNodeCluster::POST_ANIM_OP_INDEX][0]);
			FPlatformMisc::Prefetch(&Cluster->AnimOps[FUAFAnimNodeCluster::POST_ANIM_OP_INDEX][8]);

			FUAFAnimGraphUpdateContext& UpdateContext = TraversalContext.UpdateContext;

			// PostUpdate could evict nodes, cache the initial count
			// Because we iterate backwards starting at the leaves, eviction is fine
			const uint32 NumNodes = Cluster->NumNodes;

			// Call PostUpdate on nodes that implement it
			const uint16 ExcessMask = ~(1 << NumNodes);
			const uint32 LastNodeIndex = NumNodes - 1;
			uint32 HasPostUpdateBitset = ExcessMask & Cluster->HasPostUpdateBitset;
			while (HasPostUpdateBitset != 0)
			{
				const uint32 LowestSetBit = HasPostUpdateBitset & -HasPostUpdateBitset;

				// Because we call PostUpdate in the opposite order from PreUpdate, our bit set is reversed
				const uint32 NodeIndex = LastNodeIndex - FMath::CountTrailingZeros(HasPostUpdateBitset);

				// Mask out the bit we just consumed
				HasPostUpdateBitset ^= LowestSetBit;

				FUAFAnimNode* AnimNode = Cluster->Nodes[NodeIndex];

				UE_UAF_ANIM_NODE_CLUSTER_LOG(Display, TEXT("[0x%p] PostUpdate cluster node [0x%p] (%s)"), Cluster, AnimNode, *AnimNode->GetDebugName());

				// We've already visited this node once, time to post-update
				AnimNode->PostUpdate(UpdateContext);
			}

#if DO_CHECK
			// When checks are enabled, we process each node
			for (uint32 NodeIndex = 0; NodeIndex < NumNodes; ++NodeIndex)
			{
				FUAFAnimNode* AnimNode = Cluster->Nodes[NodeIndex];

				checkf(AnimNode->ReferenceCount != 0, TEXT("The last reference to this node was removed during the traversal."));
				AnimNode->PostUpdateCounter = UpdateContext.GetUpdateCounter();
				checkf(AnimNode->PreUpdateCounter == AnimNode->PostUpdateCounter, TEXT("Pre/Post update counters mismatch."));
				checkf(AnimNode->GetPostAnimOp() || AnimNode->GetNumChildren() != 0, TEXT("Leaf nodes without children must have a PostAnimOp to produce an output."));
			}
#endif

			// Append our PostAnimOps
			TraversalContext.AnimOps.Append(&Cluster->AnimOps[FUAFAnimNodeCluster::POST_ANIM_OP_INDEX][FUAFAnimNodeCluster::MAX_NODES_PER_CLUSTER - Cluster->NumAnimOps[FUAFAnimNodeCluster::POST_ANIM_OP_INDEX]], Cluster->NumAnimOps[FUAFAnimNodeCluster::POST_ANIM_OP_INDEX]);
		}
	};

	TArray<FUAFAnimOp*> UpdateGraphWithClusters(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode& RootNode)
	{
		using namespace Private;

		SCOPED_NAMED_EVENT(AnimNode_UpdateGraph, FColor::Orange);

		FMemStack& MemStack = FMemStack::Get();
		FMemMark Mark(MemStack);

		TArray<FUAFAnimOp*, TMemStackAllocator<>> AnimOps;
		AnimOps.Reserve(32);

		// Nodes read how many AnimOps we appended through the context, see GetNumAnimOps
		// Only a node that is not in a cluster reads a true value: a cluster appends the AnimOps of its nodes together
		const TArray<FUAFAnimOp*, TMemStackAllocator<>>* PreviousClusterAnimOps = Context.ClusterAnimOps;
		Context.ClusterAnimOps = &AnimOps;

		// Our root always has full weight
		RootNode.SetTotalWeight(1.0f);

		// The last cluster we processed
		FUAFAnimNodeCluster* PreviousCluster = nullptr;

		// Add the graph root to kick start the evaluation process
		FUAFUpdateTraversalEntry RootEntry;
		if (RootNode.ClusterHandle.IsValid())
		{
			PreviousCluster = RootNode.ClusterHandle.GetCluster();
			RootEntry = FUAFUpdateTraversalEntry(PreviousCluster, EUAFUpdateStep::PreUpdate);
		}
		else
		{
			RootEntry = FUAFUpdateTraversalEntry(&RootNode, EUAFUpdateStep::PreUpdate);
		}

		FUAFUpdateTraversalContext TraversalContext(MemStack, Context, AnimOps);
		TraversalContext.NodesPendingUpdateStackTop = &RootEntry;

		// Process every node twice: pre-update and post-update
		while (TraversalContext.NodesPendingUpdateStackTop != nullptr)
		{
			// Grab the top most entry
			FUAFUpdateTraversalEntry* Entry = TraversalContext.NodesPendingUpdateStackTop;

			if (Entry->DesiredStep == EUAFUpdateStep::PreUpdate)
			{
				// Leave our entry on top of the stack, we'll need to call PostUpdate once the children
				// we'll push on top finish
				Entry->DesiredStep = EUAFUpdateStep::PostUpdate;

				if (Entry->bIsCluster)
				{
					FUAFAnimNodeUpdater::PreUpdateCluster(TraversalContext, Entry->Cluster);
					PreviousCluster = Entry->Cluster;
				}
				else
				{
					FUAFAnimNodeUpdater::PreUpdateSingleNode(TraversalContext, PreviousCluster, Entry->Node);
				}
			}
			else
			{
				if (Entry->bIsCluster)
				{
					FUAFAnimNodeUpdater::PostUpdateCluster(TraversalContext, Entry->Cluster);
				}
				else
				{
					FUAFAnimNodeUpdater::PostUpdateSingleNode(TraversalContext, Entry->Node);
				}

				// Now that we are done processing this entry, we can pop it
				TraversalContext.NodesPendingUpdateStackTop = Entry->PrevStackEntry;

				// This entry is no longer used, add it to the free list
				Entry->NextFreeEntry = TraversalContext.FreeEntryList;
				TraversalContext.FreeEntryList = Entry;

				// Break and continue to the next top-most entry
				// It is either a sibling ready for its post-update or our parent entry ready for its post-update
			}
		}

		Context.ClusterAnimOps = PreviousClusterAnimOps;

		return TArray<FUAFAnimOp*>(AnimOps);	// Copy with an exact size
	}

	void DestroyClusters(FUAFAnimNode& RootNode)
	{
		TArray<FUAFAnimNode*> AnimNodeStack;
		AnimNodeStack.Add(&RootNode);

		while (!AnimNodeStack.IsEmpty())
		{
			FUAFAnimNode* AnimNode = AnimNodeStack.Pop();
			if (AnimNode == nullptr)
			{
				continue;
			}

			if (AnimNode->ClusterHandle.IsOwner())
			{
				FUAFAnimNodeCluster::ReleaseCluster(*AnimNode);
			}
			AnimNode->ClusterHandle.Reset();

			for (FUAFAnimNode* ChildNode : AnimNode->GetChildren())
			{
				AnimNodeStack.Add(ChildNode);
			}
		}
	}
#endif

	FUAFEvaluateValuesArgs::FUAFEvaluateValuesArgs(
		UObject* InHostObject,
		TNonNullPtr<UAbstractSkeletonSetBinding> InSkeletonSetBinding, FName InSkeletonSetName, USkeletalMesh* InSkeletalMesh, int32 InLOD,
		TNonNullPtr<UAbstractSkeletonLabelBinding> InSkeletonLabelBinding,
		const TArray<FUAFAnimOp*>& InAnimOps, const FReferencePose& InReferencePose)
		: HostObject(InHostObject)
		, ReferencePose(InReferencePose)
		, AnimOps(InAnimOps)
		, SkeletonSetBinding(InSkeletonSetBinding)
		, SkeletonLabelBinding(InSkeletonLabelBinding)
		, SkeletalMesh(InSkeletalMesh)
		, SkeletonSetName(InSkeletonSetName)
		, LOD(InLOD)
	{
	}

	void EvaluateAnimOpValues(FUAFAnimOpValueEvaluator& Evaluator, TConstArrayView<FUAFAnimOp*> AnimOps)
	{
		TUAFStack<FPoseValueBundleCoWRef>& EvaluationStack = Evaluator.GetEvaluationStack();

		// The walk jumps over the AnimOps that a skip covers
		ForEachExecutedAnimOp(AnimOps, [&Evaluator, &EvaluationStack](FUAFAnimOp& AnimOp)
		{
			if (EvaluationStack.Num() < AnimOp.GetNumInputs()) [[unlikely]]
			{
				UE_LOGF(LogAnimation, Warning, "Too few inputs provided, AnimOp will be skipped.");
				return;
			}

#if DO_CHECK
			int32 NumStackInputs = EvaluationStack.Num();
#endif

			AnimOp.EvaluateValues(Evaluator);

#if UE_UAF_VALIDATE_MAPPED_VALUES
			Evaluator.ValidateAnimOpOutput(AnimOp);
#endif

#if DO_CHECK
			{
				// Simulate what the AnimOp should have consumed and produced
				const TArray<const FUAFAnimOp*> FlatAnimOps = FlattenAnimOps(&AnimOp);
				for (const FUAFAnimOp* FlatAnimOp : FlatAnimOps)
				{
					// Consume our inputs
					if (ensureMsgf(NumStackInputs >= FlatAnimOp->GetNumInputs(), TEXT("Not enough inputs for this AnimOp to consume.")))
					{
						NumStackInputs -= FlatAnimOp->GetNumInputs();

						// Produce our outputs
						NumStackInputs += FlatAnimOp->GetNumOutputs();
					}
				}

				// Validate that it did what it said it would do
				ensureMsgf(EvaluationStack.Num() == NumStackInputs, TEXT("Unexpected number of evaluation stack entries after AnimOp executed (mismatch between expected behavior of NumInputs/NumOutputs and what the AnimOp actually did)."));
			}
#endif
		});
	}

	// Always fully populates OutputValues. The bind pose is used when AnimOps generate nothing usable or when failing to evaluate.
    // Callers shouldn't prime OutputValues with the bind pose themselves.
	void EvaluateValues(const FUAFEvaluateValuesArgs& Args, FAnimNextGraphLODPose& OutputValues)
	{
		SCOPED_NAMED_EVENT(AnimNode_EvaluateValues, FColor::Orange);

		UObject* HostObject = Args.GetHostObject();
		const UE::UAF::FReferencePose& RefPose = Args.GetReferencePose();
		const TArray<FUAFAnimOp*>& AnimOps = Args.GetAnimOps();
		const int32 LOD = Args.GetLOD();
		UAbstractSkeletonSetBinding* SetBinding = Args.GetSkeletonSetBinding();
		UAbstractSkeletonLabelBinding* LabelBinding = Args.GetSkeletonLabelBinding();
		FName SetName = Args.GetSkeletonSetName();
		USkeletalMesh* SkeletalMesh = Args.GetSkeletalMesh();

		TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(SetBinding, LabelBinding, SkeletalMesh, SetName);
		if (!RootContext.IsSet())
		{
			// Without a named set there is nothing for the AnimOps to produce values against.
			UE_LOGF(LogAnimation, Warning, "Value evaluation could not resolve its named set, the bind pose will be used.");

			OutputValues.LODPose.SetRefPose();
			OutputValues.Curves.Empty();
			OutputValues.Attributes.Empty();

			return;
		}

		FUAFAnimOpValueEvaluator Evaluator(HostObject, MoveTemp(*RootContext), LOD);

#if UAF_TRACE_ENABLED
		Evaluator.DebugContext = Args.DebugContext;
#endif

#if UE_ENABLE_DEBUG_DRAWING
		Evaluator.SetDebugDrawInterface(Args.GetDebugDrawInterface());
#endif

		EvaluateAnimOpValues(Evaluator, AnimOps);

		TUAFStack<FPoseValueBundleCoWRef>& EvaluationStack = Evaluator.GetEvaluationStack();

		const FValueSpace ExpectedValueSpace(EValueSpaceType::Local);
		const FPoseValueBundle* BundleToConvert = nullptr;

		if (!EvaluationStack.IsEmpty()) [[likely]]
		{
			if (EvaluationStack.Num() > 1) [[unlikely]]
			{
				UE_LOGF(LogAnimation, Warning, "Value evaluation produced too many results, first one will be used.");
			}

			const FPoseValueBundleCoWRef* OutputBundleRef = EvaluationStack.Peek();
			const FPoseValueBundle& OutputBundle = OutputBundleRef->Get();
			
			if (!OutputBundle.IsEmpty()) [[likely]]
			{
				if (OutputBundle.GetValueSpace() == ExpectedValueSpace) [[likely]]
				{
					BundleToConvert = &OutputBundle;
				}
				else
				{
					UE_LOGF(LogAnimation, Warning, "Value evaluation produced a result not in local space, the bind pose will be used.");
				}
			}
			else
			{
				UE_LOGF(LogAnimation, Verbose, "Value evaluation produced an empty result, the bind pose will be used.");
			}
		}

		FPoseValueBundleStack DefaultValueBundle(Evaluator.GetActiveNamedSet());
		if (BundleToConvert == nullptr)
		{
			DefaultValueBundle.InitPoseWithValueSpace(ExpectedValueSpace);
			BundleToConvert = &DefaultValueBundle;
		}

		ConvertBones(*BundleToConvert, OutputValues.LODPose);
		ConvertCurves(*BundleToConvert, OutputValues.Curves);
		ConvertAttributes(*BundleToConvert, OutputValues.Attributes);
	}

	void EvaluateNotifies(UObject* HostObject, const TArray<FUAFAnimOp*>& AnimOps, FUAFNotifyEvaluationResult& OutResult)
	{
		SCOPED_NAMED_EVENT(AnimNode_EvaluateNotifies, FColor::Orange);

		FUAFAnimOpNotifyEvaluator Evaluator(HostObject, OutResult);

		// The walk jumps over the AnimOps that a skip covers, so their notifies do not fire
		ForEachExecutedAnimOp(AnimOps, [&Evaluator](FUAFAnimOp& AnimOp)
		{
			if (!AnimOp.HasEvaluateNotifies()) [[likely]]
			{
				// We skip AnimOps that don't implement EvaluateNotifies since most of them don't
				return;
			}

			AnimOp.EvaluateNotifies(Evaluator);
		});
	}

	TArray<FUAFSyncContributor> EvaluateSyncContributors(const TArray<FUAFAnimOp*>& AnimOps)
	{
		SCOPED_NAMED_EVENT(AnimNode_EvaluateSyncContributors, FColor::Orange);

		// TODO: Use AnimOps to compute our phase contributors, we'll need them for the next update
		// The loop must use ForEachExecutedAnimOp, as EvaluateNotifies does
		return TArray<FUAFSyncContributor>();
	}
}

#ifdef _MSC_VER
	#pragma warning (pop)
#endif
