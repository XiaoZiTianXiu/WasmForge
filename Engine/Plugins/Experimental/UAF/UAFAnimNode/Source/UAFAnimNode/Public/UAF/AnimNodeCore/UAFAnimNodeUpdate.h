// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EngineDefines.h"
#include "LODPose.h"
#include "Notify/UAFNotifyDispatchEntry.h"
#include "UAFAnimNodeTrace.h"
#include "UAF/UAFStackAllocator.h"
#include "UAF/AnimNodeCore/UAFAnimNodeConfig.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceCache.h"
#include "UAF/AnimNodeCore/UAFScopedTypeId.h"

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
#include "Misc/MemStack.h"
#endif

#define UE_API UAFANIMNODE_API

struct FAnimNextGraphLODPose;
struct FAnimNotifyEventReference;
struct FRigUnit_RunAnimNode;
struct FUAFAssetInstance;
class UAbstractSkeletonSetBinding;
class UAbstractSkeletonLabelBinding;

#if UE_ENABLE_DEBUG_DRAWING
struct FRigVMDrawInterface;
#endif

namespace UE::UAF
{
	namespace Private
	{
		struct FUAFUpdateNodeEntry;
	}

	class FUAFAnimNode;
	class FUAFAnimNodeReferenceCollector;
	class FUAFAnimNotifyCollector;
	struct FUAFAnimOp;
	struct FUAFNotifyEvaluationResult;
	class FUAFAnimOpValueEvaluator;

	template<class InterfaceType> InterfaceType* CastChecked(FUAFAnimNode* Node);
}

namespace UE::UAF
{
	// A generic iteration result enum
	enum class EUAFIterationResult : uint8
	{
		// Iteration will continue to the next element
		Continue,

		// Iteration will stop
		Stop,
	};

	/**
	 * FUAFAnimGraphUpdateContext
	 *
	 * Contains the necessary machinery for traversal during the update pass.
	 */
	class FUAFAnimGraphUpdateContext
	{
	public:
		UE_NONCOPYABLE(FUAFAnimGraphUpdateContext);	// We disallow copy/move semantics

		UE_API FUAFAnimGraphUpdateContext(UObject* HostObject, FUAFAssetInstance* VariablesOwner, FUAFAnimNodeReferenceCollector& GCReferences, float DeltaTime);
		UE_API ~FUAFAnimGraphUpdateContext();

		// Returns the current update context in use on this thread or nullptr if none are within our current scope
		[[nodiscard]] UE_API static FUAFAnimGraphUpdateContext* GetCurrentFromTLS();
	
		// Returns the UAF asset that owns the shared variables
		[[nodiscard]] FUAFAssetInstance* GetVariablesOwner() const;

		// Returns whether a node can build a subtree from the specified asset. Returns false, and logs a warning, if the
		// asset is already in use higher in the graph: an instance of it hosts the current variables owner, or is the owner.
		// Call this before the node pushes its own instance as the variables owner.
		// Building an asset inside itself recurses, and node construction cannot stop a recursion yet, so this forbids
		// every use of an asset inside itself. This is temporary until node construction stops recursing (UE-369314).
		// The same asset can still be in use more than once side by side.
		[[nodiscard]] UE_API bool CanUseAsset(const UObject* Asset) const;

		// Returns the object that hosts the current graph
		[[nodiscard]] UObject* GetHostObject() const;

		// Returns a reference collector for anim nodes that need exposure to GC
		[[nodiscard]] FUAFAnimNodeReferenceCollector& GetGCReferences();

		// Returns how much time should the update pass advance by factoring in the current play rate scaling
		[[nodiscard]] float GetDeltaTime() const;

		// Returns how much time should the update pass advance by
		[[nodiscard]] float GetUpdateDeltaTime() const;

		// Returns the currently applied play rate when computing the delta time
		[[nodiscard]] float GetPlayRate() const;

		// Returns the total blend weight of the node currently updating
		[[nodiscard]] float GetTotalWeight() const;

		// Returns whether or not the sub-hierarchy currently updating is blending out
		// Only a transition gives a direction to a weight, so only a transition marks a pose as blending out
		// @see FUAFBlendOutModifierNode
		[[nodiscard]] bool IsBlendingOut() const;

		// Returns the node the update traversal is currently visiting, or nullptr outside of a traversal
		[[nodiscard]] const FUAFAnimNode* GetCurrentActiveNode() const;

		// Pushes a new play rate scale on top of the stack
		// Nodes must only push during their PreUpdate but the context owner can push at any time
		UE_API void PushPlayRate(float PlayRate);

		// Pops the most recent play rate scale from the top of the stack
		// Nodes must only pop during their PostUpdate but the context owner can pop at any time
		UE_API void PopPlayRate();

		// Pushes a new blending out state on top of the stack
		// The flag is sticky: once a sub-hierarchy blends out, everything below it blends out as well
		// Nodes must only push during their PreUpdate but the context owner can push at any time
		UE_API void PushIsBlendingOut(bool bIsBlendingOut);

		// Pops the most recent blending out state from the top of the stack
		// Nodes must only pop during their PostUpdate but the context owner can pop at any time
		UE_API void PopIsBlendingOut();

		// Pushes a new update delta time on top of the stack, replacing how much time the sub-hierarchy
		// advances by. Any play rate scaling in effect still applies on top of it.
		// Use this to drive a sub-hierarchy from a clock other than the one advancing the graph.
		// Nodes must only push during their PreUpdate but the context owner can push at any time
		UE_API void PushDeltaTime(float InUpdateDeltaTime);

		// Pops the most recent update delta time from the top of the stack
		// Nodes must only pop during their PostUpdate but the context owner can pop at any time
		UE_API void PopDeltaTime();

		// Pushes a new weight on top of the stack, multiplied with the prior total weight. Read it with GetTotalWeight.
		// The update traversal pushes the edge weight of every node (see FUAFAnimNode::GetChildBlendWeight)
		// automatically, so a node does not push its own edge weight.
		// Nodes must only push during their PreUpdate but the context owner can push at any time
		UE_API void PushRelativeWeight(float ChildWeight);

		// Pushes a new weight on top of the stack, replacing the prior total weight. Read it with GetTotalWeight.
		// Use this when a node knows the weight its descendants reach the output with better than the product of
		// the edge weights. The descendants multiply their own edge weights into this value.
		// Nodes must only push during their PreUpdate but the context owner can push at any time
		UE_API void PushAbsoluteWeight(float TotalWeight);

		// Pops the most recent relative or absolute weight from the top of the stack
		// Nodes must only pop during their PostUpdate but the context owner can pop at any time
		UE_API void PopWeight();

		// Returns the number of AnimOps the traversal has appended so far, or 0 outside of a traversal
		// During its PreUpdate, a node reads the index its PreAnimOp is appended at; during its PostUpdate, the
		// index of its PostAnimOp. A node that runs a FUAFSkipAnimOp computes the jump with this. Only true for a
		// node that the cluster traversal does not place in a cluster, see EUAFAnimNodeChangeRate::Always
		[[nodiscard]] int32 GetNumAnimOps() const;

		// Pushes a variables owner for a child sub-hierarchy, e.g. a referenced graph's
		// instance. Children resolve Local variables against it; Internal variables
		// resolve up the host chain.
		// Nodes must only push during their PreUpdate and pop during their PostUpdate.
		UE_API void PushVariablesOwner(FUAFAssetInstance* InVariablesOwner);

		// Pops the most recent variables owner and restores the previous one
		UE_API void PopVariablesOwner();

		// Sets a Target Phase todo: probably this needs some sort of Phase Id for multi phase support
		UE_API void SetTargetPhase(float TargetPhase);

		// Clears Target Phase
		UE_API void ClearTargetPhase();

		// Gets the Target Phase returning true if one has been set, and false otherwise
		UE_API bool GetTargetPhase(float& OutTargetPhase) const;

		// Pushes a new scoped type onto the scoped type stack
		// This can be use by parent nodes to expose inner details to their children
		// Once pushed, a child can query for a scoped type and use it directly
		// 
		// Example usage:
		// struct FMyScopedData
		// {
		//     // Scoped Types must declare a static constexpr TypeId
		//     static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("FMyScopedData"));
		// 
		//     // Some data and functions go here
		// };
		// 
		// void FMyNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
		// {
		//     // Push MyData, a member of our node
		//     Context.PushScoped(&MyScopedData);
		// }
		// 
		// void FMyNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
		// {
		//     Context.PopScoped(&MyScopedData);
		// }
		// 
		// void FSomeChild::PreUpdate(FUAFAnimGraphUpdateContext& Context)
		// {
		//     if (FMyScopedData* MyScopedData = Context.FindScoped<FMyScopedData>())
		//     {
		//         // Do something with parent owned scoped data
		//     }
		// }
		//
		// A node can also push scoped data in its constructor, or during a rebuild in its PreUpdate, so that the
		// nodes it constructs can read it. It must pop the data before it returns. TUAFScopedTypeGuard does both:
		//
		// FMyNode::FMyNode(FUAFAnimGraphUpdateContext& Context)
		// {
		//     TUAFScopedTypeGuard ScopedDataGuard(Context, &MyScopedData);
		//     AddChild(ChildDesc->CreateInstance(Context));
		// }
		//
		// Nodes must only push during their PreUpdate or their construction but the context owner can push at any time
		template<class ScopedType>
		void PushScoped(ScopedType* ScopedData);

		// Pops a scoped type from the scoped type stack
		// Nodes must only pop during their PostUpdate, or before the PreUpdate or the construction that pushed it
		// returns, but the context owner can pop at any time
		// @see FUAFAnimGraphUpdateContext::PushScoped for details
		template<class ScopedType>
		void PopScoped(ScopedType* ScopedData);

		// Returns the top-most scoped type of the specified type
		// @see FUAFAnimGraphUpdateContext::PushScoped for details
		template<class ScopedType>
		ScopedType* FindScoped();

		// Iterates over every scoped type instance of the specified type, calling the specified function for each one
		// @see FUAFAnimGraphUpdateContext::PushScoped for details
		template<class ScopedType>
		void ForEachScoped(TFunctionRef<EUAFIterationResult(ScopedType*)> Function);

		// Returns the allocator to use for temporary data tied to a node's lifetime
		FUAFStackAllocator& GetStackAllocator();

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		// Invalidates any interface cache that traversed through the specified node
		void InvalidateInterfaceCaches(const FUAFAnimNode& AnimNode);
#endif

#if DO_CHECK
		// Debug counter used to enforce invariants
		[[nodiscard]] uint32 GetUpdateCounter() const;
#endif

#if UAF_TRACE_ENABLED
		// Returns the shared per-frame debug context (outer graph id + recording time) for value tracing
		FUAFAnimDebugContext& GetDebugContext();
		const FUAFAnimDebugContext& GetDebugContext() const;
#endif
	private:
		void QueueForDestruction(FUAFAnimNode* AnimNode);

		struct FScopedTypeStackEntry
		{
			// The scoped type id
			FUAFScopedTypeId TypeId;

			// A pointer to the scoped data
			void* ScopedData = nullptr;

			// The previous entry on the stack
			FScopedTypeStackEntry* PrevStackEntry = nullptr;

#if DO_CHECK
			// The node that pushed this stack entry
			FUAFAnimNode* Owner = nullptr;
#endif
		};

		struct FPlayRateStackEntry
		{
			// The play rate at the time when the entry was pushed on the stack
			float PlayRate = 1.0f;

			// The previous entry on the stack
			FPlayRateStackEntry* PrevStackEntry = nullptr;

#if DO_CHECK
			// The node that pushed this stack entry
			FUAFAnimNode* Owner = nullptr;
#endif
		};

		struct FIsBlendingOutStackEntry
		{
			// The blending out state at the time when the entry was pushed on the stack
			bool bIsBlendingOut = false;

			// The previous entry on the stack
			FIsBlendingOutStackEntry* PrevStackEntry = nullptr;

#if DO_CHECK
			// The node that pushed this stack entry
			FUAFAnimNode* Owner = nullptr;
#endif
		};

		struct FDeltaTimeStackEntry
		{
			// The update delta time at the time when the entry was pushed on the stack
			float UpdateDeltaTime = 0.0f;

			// The previous entry on the stack
			FDeltaTimeStackEntry* PrevStackEntry = nullptr;

#if DO_CHECK
			// The node that pushed this stack entry
			FUAFAnimNode* Owner = nullptr;
#endif
		};

		FUAFAnimGraphUpdateContext* PreviousContext = nullptr;

		UObject* HostObject = nullptr;
		FUAFAssetInstance* VariablesOwner = nullptr;

		// Previous owners; PushVariablesOwner saves the current owner here, PopVariablesOwner restores it.
		TArray<FUAFAssetInstance*, TInlineAllocator<4>> VariablesOwnerStack;

		// A stack that tracks scoped types which are pushed/popped by nodes
		FScopedTypeStackEntry ScopedTypeStackTop;

		// A stack that tracks play rate scaling as nodes push/pop scale factors
		FPlayRateStackEntry PlayRateStackTop;

		// A stack that tracks the blending out flag as transitions push/pop it around the pose that fades away
		FIsBlendingOutStackEntry IsBlendingOutStackTop;
		// A stack that tracks the update delta time as nodes push/pop their own clock
		FDeltaTimeStackEntry DeltaTimeStackTop;

		// The AnimOps that the current traversal appends to, only valid within an update pass. Read through
		// GetNumAnimOps. The cluster traversal uses a different allocator, so it has a pointer of its own
		const TArray<FUAFAnimOp*>* AnimOps = nullptr;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		const TArray<FUAFAnimOp*, TMemStackAllocator<>>* ClusterAnimOps = nullptr;
#endif

		struct FWeightStackEntry
		{
			// The accumulated total blend weight (product of all ancestor blend weights) at push time
			float Weight = 1.0f;

			// The previous entry below this one on the stack
			FWeightStackEntry* PrevStackEntry = nullptr;

#if DO_CHECK
			// The node whose traversal entry pushed this stack entry (for balanced push/pop validation)
			FUAFAnimNode* Owner = nullptr;
#endif
		};

		// A stack tracking the total node weight as the traversal descends/ascends weighted blend children.
		// Single-child passthrough chains never push, so they cost nothing and read the inherited top.
		FWeightStackEntry WeightStackTop;

		struct FTargetPhaseState
		{
			bool IsSet() const
			{
				return bIsSet;
			}
			
			float Get() const
			{
				return Phase;
			}
		
			void Set(float InPhase)
			{
				Phase = InPhase;
				bIsSet = true;
			}
			
			void Clear()
			{
				Phase = 0;
				bIsSet = false;
			}
		private:
			float Phase = 0;
			bool bIsSet = false;
		};
		
		// Target Phase 
		// todo: probably needs support for Phase Ids.  (maybe can just be a map from Id to float)
		FTargetPhaseState TargetPhase;
		
		// The delta time as currently scaled by the play rate
		float DeltaTime = 0.0f;

		// The unscaled delta time used by the update pass
		float UpdateDeltaTime = 0.0f;

		// The stack allocator to use for temporary data tied to a node's scope between its PreUpdate and its PostUpdate
		FUAFStackAllocator StackAllocator;

		// The stack frame that matches the context lifetime (constructor/destructor)
		FUAFStackFrame ContextFrame;

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		// The list of interface caches currently in scope
		TArray<FUAFAnimNodeInterfaceCache*> InterfaceCaches;

		// A stack to keep track of how many interface caches each node has pushed
		TArray<uint32> NumInterfaceCacheStack;
#endif

		FUAFAnimNodeReferenceCollector& GCReferences;

		TArray<FUAFAnimNode*> NodesPendingDestruction;

		// The node the traversal is currently visiting, only valid within an update pass
		FUAFAnimNode* CurrentActiveNode = nullptr;

#if DO_CHECK
		void EnsureTraversalStacksAreEmpty();
		void EnsureTraversalStacksArePopped();
		UE_API bool IsNodePreUpdating(FUAFAnimNode* AnimNode);
		UE_API bool IsNodePostUpdating(FUAFAnimNode* AnimNode);

		// Debug counter used to enforce invariants
		uint32 UpdateCounter = 0;
#endif

#if UAF_TRACE_ENABLED
		FUAFAnimDebugContext DebugContext;
#endif

		friend UE_API TArray<FUAFAnimOp*> UpdateGraph(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode& RootNode);
		friend FUAFAnimNode;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		friend UE_API TArray<FUAFAnimOp*> UpdateGraphWithClusters(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode& RootNode);
#endif
	};

	// Updates the specified animation graph and advances time forward
	// This populates a list of AnimOps
	UE_API TArray<FUAFAnimOp*> UpdateGraph(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode& RootNode);

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
	UE_API TArray<FUAFAnimOp*> UpdateGraphWithClusters(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode& RootNode);
	UE_API void DestroyClusters(FUAFAnimNode& RootNode);
#endif

	/**
	 * TUAFScopedTypeGuard
	 *
	 * Pushes scoped data on construction and pops it on destruction, so that every return path pops it.
	 * Use it when a node publishes scoped data to the nodes it constructs, in its constructor or during a rebuild in
	 * its PreUpdate. A push in PreUpdate that lasts until PostUpdate still needs PushScoped and PopScoped.
	 * @see FUAFAnimGraphUpdateContext::PushScoped
	 */
	template<class ScopedType>
	class TUAFScopedTypeGuard
	{
	public:
		UE_NONCOPYABLE(TUAFScopedTypeGuard);

		UE_NODISCARD_CTOR TUAFScopedTypeGuard(FUAFAnimGraphUpdateContext& InContext, ScopedType* InScopedData)
			: Context(InContext)
			, ScopedData(InScopedData)
		{
			Context.PushScoped(ScopedData);
		}

		~TUAFScopedTypeGuard()
		{
			Context.PopScoped(ScopedData);
		}

	private:
		FUAFAnimGraphUpdateContext& Context;
		ScopedType* ScopedData;
	};

	/**
	 * FUAFEvaluateValuesArgs
	 *
	 * Contains the necessary machinery for evaluating a list of AnimOps to produce a set of output values.
	 */
	class FUAFEvaluateValuesArgs
	{
	public:
		UE_NONCOPYABLE(FUAFEvaluateValuesArgs);	// We disallow copy/move semantics

		UE_API FUAFEvaluateValuesArgs(
			UObject* HostObject,
			TNonNullPtr<UAbstractSkeletonSetBinding> SkeletonSetBinding, FName SkeletonSetName, USkeletalMesh* SkeletalMesh, int32 LOD,
			TNonNullPtr<UAbstractSkeletonLabelBinding> SkeletonLabelBinding,
			const TArray<FUAFAnimOp*>& AnimOps, const FReferencePose& ReferencePose);

		// Returns the object that hosts the current graph
		[[nodiscard]] UObject* GetHostObject() const;

		// Returns the list of AnimOps used to produce our output values
		[[nodiscard]] const TArray<FUAFAnimOp*>& GetAnimOps() const;

		// Returns the reference pose used to produce our output values
		[[nodiscard]] const FReferencePose& GetReferencePose() const;

		// Returns the current LOD used to produce our output values
		[[nodiscard]] int32 GetLOD() const;

		// Returns the abstract skeleton set binding asset used to produce our output values
		[[nodiscard]] TNonNullPtr<UAbstractSkeletonSetBinding> GetSkeletonSetBinding() const;

		// Returns the abstract skeleton label binding asset used to produce our output values
		[[nodiscard]] TNonNullPtr<UAbstractSkeletonLabelBinding> GetSkeletonLabelBinding() const;

		// Returns the abstract skeleton set name used to produce our output values
		[[nodiscard]] FName GetSkeletonSetName() const;

		// Returns the skeletal mesh used to produce our output values
		[[nodiscard]] USkeletalMesh* GetSkeletalMesh() const;

#if UAF_TRACE_ENABLED
		FUAFAnimDebugContext DebugContext;
#endif

#if UE_ENABLE_DEBUG_DRAWING
		// Returns the RigVM debug draw interface
		[[nodiscard]] FRigVMDrawInterface* GetDebugDrawInterface() const;

		// Sets the RigVM debug draw interface
		void SetDebugDrawInterface(FRigVMDrawInterface* InDebugDrawInterface);
#endif

	private:
		UObject* HostObject = nullptr;

		const FReferencePose& ReferencePose;
		const TArray<FUAFAnimOp*>& AnimOps;

		UAbstractSkeletonSetBinding* SkeletonSetBinding = nullptr;
		UAbstractSkeletonLabelBinding* SkeletonLabelBinding = nullptr;
		USkeletalMesh* SkeletalMesh = nullptr;
		FName SkeletonSetName;

		int32 LOD = 0;

#if UE_ENABLE_DEBUG_DRAWING
		FRigVMDrawInterface* DebugDrawInterface = nullptr;
#endif

		friend FRigUnit_RunAnimNode;
	};

	// Evaluates the specified AnimOps to produce our value bundle (pose, curves, attributes, etc)
	UE_API void EvaluateValues(const FUAFEvaluateValuesArgs& Args, FAnimNextGraphLODPose& OutputValues);

	// Runs the specified top-level AnimOps on the evaluation stack of an evaluator, as EvaluateValues does
	// It jumps over the AnimOps that a FUAFSkipAnimOp covers
	UE_API void EvaluateAnimOpValues(FUAFAnimOpValueEvaluator& Evaluator, TConstArrayView<FUAFAnimOp*> AnimOps);

	// Evaluates the specified AnimOps to produce a list of notifies to fire & any other notify related data needed
	UE_API void EvaluateNotifies(UObject* HostObject, const TArray<FUAFAnimOp*>& AnimOps, FUAFNotifyEvaluationResult& OutResult);

	// Encapsulates a phase synchronization contributor
	struct FUAFSyncContributor
	{
		// TODO
	};

	// Evaluates the specified AnimOps to produce a list of phase synchronization contributors
	UE_API TArray<FUAFSyncContributor> EvaluateSyncContributors(const TArray<FUAFAnimOp*>& AnimOps);

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline FUAFAssetInstance* FUAFAnimGraphUpdateContext::GetVariablesOwner() const
	{
		return VariablesOwner;
	}

	inline UObject* FUAFAnimGraphUpdateContext::GetHostObject() const
	{
		return HostObject;
	}

	inline FUAFAnimNodeReferenceCollector& FUAFAnimGraphUpdateContext::GetGCReferences()
	{
		return GCReferences;
	}

	inline float FUAFAnimGraphUpdateContext::GetDeltaTime() const
	{
		return DeltaTime;
	}

	inline float FUAFAnimGraphUpdateContext::GetUpdateDeltaTime() const
	{
		return UpdateDeltaTime;
	}

	inline float FUAFAnimGraphUpdateContext::GetPlayRate() const
	{
		return PlayRateStackTop.PlayRate;
	}

	template<class ScopedType>
	inline void FUAFAnimGraphUpdateContext::PushScoped(ScopedType* ScopedData)
	{
		checkf(ScopedData != nullptr, TEXT("Cannot push a null scoped type."));

		// Shift our top entry and update it
		ScopedTypeStackTop.PrevStackEntry = new(StackAllocator) FScopedTypeStackEntry(ScopedTypeStackTop);
		ScopedTypeStackTop.TypeId = ScopedType::TypeId;
		ScopedTypeStackTop.ScopedData = ScopedData;

#if DO_CHECK
		// A node constructed outside of the traversal pushes with no active node, and a node constructed during the
		// PreUpdate of its parent pushes on behalf of that parent
		checkf(CurrentActiveNode == nullptr || IsNodePreUpdating(CurrentActiveNode), TEXT("Scoped types can only be pushed during PreUpdate, during construction, or outside of the update traversal."));
		ScopedTypeStackTop.Owner = CurrentActiveNode;
#endif
	}

	template<class ScopedType>
	inline void FUAFAnimGraphUpdateContext::PopScoped(ScopedType* ScopedData)
	{
#if DO_CHECK
		checkf(ScopedData != nullptr, TEXT("Cannot pop a null scoped type."));
		checkf(ScopedTypeStackTop.PrevStackEntry != nullptr, TEXT("Attempting to pop a scoped type when none was pushed."));
		checkf(ScopedTypeStackTop.TypeId == ScopedType::TypeId, TEXT("Attempting to pop a scoped type that doesn't match the current top entry."));
		checkf(ScopedTypeStackTop.ScopedData == ScopedData, TEXT("Attempting to pop a scoped type instance that isn't the current top entry."));
		checkf(ScopedTypeStackTop.Owner == CurrentActiveNode, TEXT("Attempting to pop a scoped type when the active node isn't the one that pushed it."));

		// The owner is the same node, so a pop during PreUpdate closes a push of that same PreUpdate, or of a
		// construction within it
		checkf(CurrentActiveNode == nullptr || IsNodePreUpdating(CurrentActiveNode) || IsNodePostUpdating(CurrentActiveNode), TEXT("Scoped types can only be popped during PostUpdate, during the PreUpdate that pushed them, or outside of the update traversal."));
#endif

		// Restore our previous scoped type
		// The memory for our entry will be reclaimed once the stack frame for the node that pushed it is popped
		ScopedTypeStackTop = *ScopedTypeStackTop.PrevStackEntry;
	}

	template<class ScopedType>
	inline ScopedType* FUAFAnimGraphUpdateContext::FindScoped()
	{
		FScopedTypeStackEntry* StackEntry = &ScopedTypeStackTop;
		while (StackEntry != nullptr)
		{
			if (StackEntry->TypeId == ScopedType::TypeId)
			{
				return static_cast<ScopedType*>(StackEntry->ScopedData);
			}

			StackEntry = StackEntry->PrevStackEntry;
		}

		// The scoped type was not found
		return nullptr;
	}

	template<class ScopedType>
	inline void FUAFAnimGraphUpdateContext::ForEachScoped(TFunctionRef<EUAFIterationResult(ScopedType*)> Function)
	{
		FScopedTypeStackEntry* StackEntry = &ScopedTypeStackTop;
		while (StackEntry != nullptr)
		{
			if (StackEntry->TypeId == ScopedType::TypeId)
			{
				const EUAFIterationResult Result = Function(static_cast<ScopedType*>(StackEntry->ScopedData));
				if (Result == EUAFIterationResult::Stop)
				{
					break;
				}
			}

			StackEntry = StackEntry->PrevStackEntry;
		}
	}

	inline float FUAFAnimGraphUpdateContext::GetTotalWeight() const
	{
		return WeightStackTop.Weight;
	}

	inline bool FUAFAnimGraphUpdateContext::IsBlendingOut() const
	{
		return IsBlendingOutStackTop.bIsBlendingOut;
	}

	inline int32 FUAFAnimGraphUpdateContext::GetNumAnimOps() const
	{
#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		if (ClusterAnimOps != nullptr)
		{
			return ClusterAnimOps->Num();
		}
#endif

		return AnimOps != nullptr ? AnimOps->Num() : 0;
	}

	inline const FUAFAnimNode* FUAFAnimGraphUpdateContext::GetCurrentActiveNode() const
	{
		return CurrentActiveNode;
	}

	inline FUAFStackAllocator& FUAFAnimGraphUpdateContext::GetStackAllocator()
	{
		return StackAllocator;
	}

#if DO_CHECK
	inline uint32 FUAFAnimGraphUpdateContext::GetUpdateCounter() const
	{
		return UpdateCounter;
	}
#endif

#if UAF_TRACE_ENABLED
	inline FUAFAnimDebugContext& FUAFAnimGraphUpdateContext::GetDebugContext()
	{
		return DebugContext;
	}

	inline const FUAFAnimDebugContext& FUAFAnimGraphUpdateContext::GetDebugContext() const
	{
		return DebugContext;
	}
#endif

	inline UObject* FUAFEvaluateValuesArgs::GetHostObject() const
	{
		return HostObject;
	}

	inline const TArray<FUAFAnimOp*>& FUAFEvaluateValuesArgs::GetAnimOps() const
	{
		return AnimOps;
	}

	inline const FReferencePose& FUAFEvaluateValuesArgs::GetReferencePose() const
	{
		return ReferencePose;
	}

	inline int32 FUAFEvaluateValuesArgs::GetLOD() const
	{
		return LOD;
	}

	inline TNonNullPtr<UAbstractSkeletonSetBinding> FUAFEvaluateValuesArgs::GetSkeletonSetBinding() const
	{
		return SkeletonSetBinding;
	}

	inline TNonNullPtr<UAbstractSkeletonLabelBinding> FUAFEvaluateValuesArgs::GetSkeletonLabelBinding() const
	{
		return SkeletonLabelBinding;
	}

	inline FName FUAFEvaluateValuesArgs::GetSkeletonSetName() const
	{
		return SkeletonSetName;
	}

	inline USkeletalMesh* FUAFEvaluateValuesArgs::GetSkeletalMesh() const
	{
		return SkeletalMesh;
	}

#if UE_ENABLE_DEBUG_DRAWING
	inline FRigVMDrawInterface* FUAFEvaluateValuesArgs::GetDebugDrawInterface() const
	{
		return DebugDrawInterface;
	}

	inline void FUAFEvaluateValuesArgs::SetDebugDrawInterface(FRigVMDrawInterface* InDebugDrawInterface)
	{
		DebugDrawInterface = InDebugDrawInterface;
	}
#endif
}

#undef UE_API
