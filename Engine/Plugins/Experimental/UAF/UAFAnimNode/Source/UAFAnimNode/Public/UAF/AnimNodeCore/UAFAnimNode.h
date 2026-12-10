// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Templates/RefCounting.h"
#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"
#include "UAF/AnimNodeCore/UAFAnimNodeCluster.h"
#include "UAF/AnimNodeCore/UAFAnimNodeClusterHandle.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceCache.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAnimNodeTrace.h"
#include "UAF/AnimNodeCore/UAFAnimNodeTypeId.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#define UE_API UAFANIMNODE_API

// Declares various implementation details for an anim node
#define UAF_DECLARE_ANIMNODE(AnimNodeName) UAF_DECLARE_ANIMNODE_WITH_ID(AnimNodeName, #AnimNodeName)

// As UAF_DECLARE_ANIMNODE, but names the type explicitly. The id is hashed from this string, so two
// node types that share an unqualified name need one of them to say which it is.
#define UAF_DECLARE_ANIMNODE_WITH_ID(AnimNodeName, AnimNodeIdString) \
	static constexpr UE::UAF::FUAFAnimNodeTypeId AnimNodeTypeId = UE::UAF::FUAFAnimNodeTypeId::MakeFromString(TEXT(AnimNodeIdString)); \
	virtual UE::UAF::FUAFAnimNodeTypeId GetTypeId() const override { return AnimNodeTypeId; }

struct FAnimNextEvaluationTask;
class FReferenceCollector;

namespace UE::UAF
{
	class FUAFNetArchive;

	// Smart pointer to an instance of FUAFAnimNode
	using FUAFAnimNodePtr = TRefCountPtr<class FUAFAnimNode>;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
	// Encodes how often anim node properties change
	enum class EUAFAnimNodeChangeRate : uint8
	{
		// The property never changes after construction
		Never = 0,

		// The property changes on demand (e.g. in reaction to an event)
		OnDemand = 1,

		// The property changes each update or extremely often
		Always = 2,
	};
#endif

	// Controls where a search through the anim node hierarchy stops
	// A modifier wraps a pose without owning it, so a search can walk past modifiers to reach the node that
	// holds the real content, or the node that drives it
	enum class EUAFAnimNodeSearchMode : uint8
	{
		// A downward search traverses all children it finds
		// An upward search returns the immediate parent
		TraverseAll,

		// The search walks past modifiers and stops at the first anim node that isn't one
		// A downward search queries that node before it stops, an upward search returns it
		StopAtNonModifier,
	};

	// An Anim Node visitor stack using the MemStack as a backing allocator and a small inline amount
	using FUAFAnimNodeVisitorStack = TArray<FUAFAnimNode*, TInlineAllocator<16, TMemStackAllocator<>>>;

	/**
	 * FUAFAnimNode
	 *
	 * An anim node instance
	 */
	class FUAFAnimNode
	{
	public:
		UE_NONCOPYABLE(FUAFAnimNode);	// We disallow copy/move semantics

		// We prohibit creating an anim node without an update context
		FUAFAnimNode() = delete;

		// Builds a node without an update context, for the clone path to read state into. It cannot be
		// updated until PostNetSerialize has wired it up.
		explicit FUAFAnimNode(EForceInit);

		// Names this node's type in a snapshot. A compile time constant, so a buffer can be read back
		// without the reflection system resolving anything.
		virtual FUAFAnimNodeTypeId GetTypeId() const;

		// Reads or writes everything this node needs to run again through the archive
		// A clone is built through the EForceInit constructor and then reads this back, so it has to cover
		// what a constructor would have derived as well as the state that accumulates. Topology is written
		// by the tree walker in UAFAnimNodeSerialization.h, not here. Nodes that take part in snapshots
		// override this. The base writes nothing: a node that does not override it and has no type id is
		// refused by a clone, but a restore onto a live tree skips its state without a word.
		// LoadAnimNodeState also reads this into a live node and never runs PostNetSerialize afterwards, so a
		// load must leave a node that was already wired up still consistent, e.g. by reading into objects the
		// node's AnimOps already point at rather than replacing them.
		UE_API virtual void NetSerialize(FUAFNetArchive& NetAr);

		// Hands every desc this node was built from to FUAFNetArchive::CollectDescriptor. Saving a tree calls
		// this on every node before any NetSerialize, so each desc has an index before a record refers to it.
		UE_API virtual void NetCollectDescriptors(FUAFNetArchive& NetAr) const;

		// Performs the context-dependent wiring a constructor would normally do, after a clone has read its
		// state and children back: registering with GC, resolving component caches, installing AnimOps.
		UE_API virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context);

		// Resets this node to its initial state
		// This must be called when a node is re-used
		// Cannot be called if the node is attached to a parent
		UE_API void Reset();

		// Returns the child at the specified index
		[[nodiscard]] const FUAFAnimNodePtr& GetChildAt(int32 ChildIndex) const;

		// Returns the first child
		[[nodiscard]] const FUAFAnimNodePtr& GetFirstChild() const;

		// Returns the node's parent, or nullptr when there is none
		// Pass StopAtNonModifier to reach the node that drives this one. Walking to the raw parent instead
		// lands on a wrapper, and because a modifier reports its child for every interface query, an upward
		// interface search that starts on a modifier walks straight back down into this node.
		[[nodiscard]] FUAFAnimNode* GetParent(EUAFAnimNodeSearchMode SearchMode = EUAFAnimNodeSearchMode::TraverseAll) const;

		// Returns the number of children held by this node
		[[nodiscard]] int32 GetNumChildren() const;

		// Returns whether or not this node holds children
		[[nodiscard]] bool HasChildren() const;

		// Returns the list of children held by this node
		[[nodiscard]] const TArray<FUAFAnimNodePtr, TInlineAllocator<2>>& GetChildren() const;

		// Returns the blend weight contribution of the given child according to this parent node
		[[nodiscard]] virtual float GetChildBlendWeight(int32 ChildIndex) const { return 1.0f; }

		// Returns whether or not this anim node is tagged as a modifier
		[[nodiscard]] bool IsModifier() const;

		// Returns the AnimOp to perform before our children evaluate theirs
		[[nodiscard]] FUAFAnimOp* GetPreAnimOp();
		[[nodiscard]] const FUAFAnimOp* GetPreAnimOp() const;

		// Returns the AnimOp to perform after our children evaluate theirs
		[[nodiscard]] FUAFAnimOp* GetPostAnimOp();
		[[nodiscard]] const FUAFAnimOp* GetPostAnimOp() const;

		// Returns a pointer to the specified interface or nullptr if the interface is not supported by the current node
		template<typename InterfaceType> [[nodiscard]] InterfaceType* FindInterface(EUAFAnimNodeSearchMode SearchMode = EUAFAnimNodeSearchMode::TraverseAll);
		template<typename InterfaceType> [[nodiscard]] const InterfaceType* FindInterface(EUAFAnimNodeSearchMode SearchMode = EUAFAnimNodeSearchMode::TraverseAll) const;

		// Returns a pointer to the specified interface or nullptr if the interface is not supported by the current node
		template<typename InterfaceType> [[nodiscard]] InterfaceType* FindInterface(TUAFAnimNodeInterfaceCache<InterfaceType>& Cache, EUAFAnimNodeSearchMode SearchMode = EUAFAnimNodeSearchMode::TraverseAll);
		template<typename InterfaceType> [[nodiscard]] const InterfaceType* FindInterface(TUAFAnimNodeInterfaceCache<InterfaceType>& Cache, EUAFAnimNodeSearchMode SearchMode = EUAFAnimNodeSearchMode::TraverseAll) const;

		// Returns a pointer to the specified interface or nullptr if the interface is not supported by the current node
		// Nodes should implement this to return interfaces they support and/or to control the traversal order of their children
		// By default, all children are traversed in the order in which they were added
		[[nodiscard]] UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack);

		// Called when garbage collection requests hard/strong object references
		// @see UObject::AddReferencedObjects
		static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
		
#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const;
		UE_API virtual UStruct* GetDebugStruct() const;
		
		UE_API uint64 GetDebugInstanceId() const;
		void SetDebugInstanceId(uint64 Id);
#endif

#if DO_CHECK
		// Tests the debug update counters to determine if Pre/PostUpdate has been called or not yet
		[[nodiscard]] bool HasPreUpdated() const;
		[[nodiscard]] bool HasPostUpdated() const;

		// Tests the debug update counters to determine if we updated at least once
		[[nodiscard]] bool HasUpdatedOnce() const;

		// Tests the debug state to determine if we are during this node's Pre/PostUpdate
		[[nodiscard]] bool IsPreUpdating() const;
		[[nodiscard]] bool IsPostUpdating() const;
#endif

	protected:
		// Only derived types can construct an anim node
		explicit FUAFAnimNode(FUAFAnimGraphUpdateContext& Context);

		// Only a friend or derived type can call the destructor to ensure FUAFAnimNodePtr is used for lifetime management
		UE_API virtual ~FUAFAnimNode();

		// Initialization function should be called within the constructor of derived types
		template<class AnimNodeType>
		void InitializeAs(FUAFAnimGraphUpdateContext& Context);

		// Main update entry point for node instances
		// This function is responsible for updating topology (e.g. managing children) and advancing time/phase
		// Called during the update pass before children have been queued and traversed
		// When choosing whether to use PreUpdate or PostUpdate, favor the former when possible
		// This is 'protected' to ensure that no one attempts to manually update untyped nodes.
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context);

		// Main update entry point for node instances
		// This function is responsible for updating topology (e.g. managing children) and advancing time/phase
		// Called during the update pass after children have been queued and traversed
		// Note that it is not possible to change the PreAnimOp while in PostUpdate as it has already been queued
		// When choosing whether to use PreUpdate or PostUpdate, favor the former when possible
		// This is 'protected' to ensure that no one attempts to manually update untyped nodes.
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context);

		// Called once before the destructor, when the update context processes its destruction queue as it ends
		// This detaches our children and we are destroyed only once they are gone, children can thus keep
		// referencing data we own (e.g. their desc). The children slots are cleared and kept.
		// Release references to other nodes held outside of our children here, releasing one in the destructor
		// triggers an ensure.
		// Overrides must call the base implementation.
		UE_API virtual void BeginDestroy(FUAFAnimGraphUpdateContext& Context);

#if DO_CHECK
		// Called after PostUpdate to validate that the specified AnimOps produce and consume the right number of inputs.
		// The current number of inputs on the evaluation stack is provided as an argument and the new number after the
		// PostAnimOp evaluates should be returned. See base implementation for details.
		UE_API virtual uint32 ValidateAnimOps(uint32 NumAnimOpInputs);
#endif

		// Adds a new child to this node and returns its index
		UE_API int32 AddChild(FUAFAnimNodePtr&& Child);
		UE_API int32 AddChild(const FUAFAnimNodePtr& Child);

		// Removes the specified child
		// Returns true on success if the child was found, false otherwise
		UE_API bool RemoveChild(const FUAFAnimNodePtr& Child);

		// Removes the child at the specified index
		UE_API void RemoveChildAt(int32 ChildIndex);

		// Sets the child at the specified index
		UE_API void SetChildAt(int32 ChildIndex, const FUAFAnimNodePtr& Child);

		// Replaces the whole list of children with the specified one
		// Nodes that track many children should favor this over a bulk reset followed by individual adds:
		// it performs a single topology update regardless of how many children are added or removed, and it
		// performs none at all when the new list matches the current one
		// Entries can be nullptr and the order of the list is preserved
		// Returns true if the list of children changed, false otherwise
		UE_API bool ReplaceChildren(TConstArrayView<FUAFAnimNodePtr> NewChildren);

		// Clears and resets the list of children without resizing the container
		UE_API void ResetChildren();

		// Reserves the specified capacity in the list of children
		void ReserveChildren(int32 Capacity);
		
		// Sets the AnimOp to perform before our children evaluate theirs
		// When choosing whether to use PreAnimOp or PostAnimOp, favor the latter when possible
		void SetPreAnimOp(FUAFAnimOp* AnimOp);

		// Sets the AnimOp to perform after our children evaluate theirs
		// When choosing whether to use PreAnimOp or PostAnimOp, favor the latter when possible
		// Must be used by leaf nodes to produce an output
		void SetPostAnimOp(FUAFAnimOp* AnimOp);

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		// Sets how often the topology of this node changes. A node with the Always rate never joins a cluster,
		// so the traversal appends its AnimOps right after its PreUpdate and its PostUpdate
		// Must be called within the node construction, before its first update
		void SetTopologyChangeRate(EUAFAnimNodeChangeRate ChangeRate);
#endif

		// Sets whether or not this node is a modifier
		void SetIsModifier(bool bIsModifier);

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		// Registers an interface cache with this node
		// Must be called within the node construction, before its first update
		// Once registered, the cache will be tracked and invalidated automatically when the graph topology changes
		UE_API void RegisterInterfaceCache(FUAFAnimNodeInterfaceCache& Cache);

		// Unregisters an interface cache
		UE_API void UnregisterInterfaceCache(FUAFAnimNodeInterfaceCache& Cache);
#endif

	private:
		// Increments the reference count
		// TRefCountPtr API
		void AddRef() const;

		// Decreases the reference count and queues this node for destruction when the count reaches zero
		// TRefCountPtr API
		void Release() const;

		// Queues this node for destruction within the current update context
		// Don't inline to avoid code bloat
		UE_API FORCENOINLINE void QueueForDestruction();

		// Calls BeginDestroy unless it has already been called
		// Returns true if BeginDestroy was called, false if it had already been called
		UE_API bool ConditionalBeginDestroy(FUAFAnimGraphUpdateContext& Context);

		// Clears this node's parent (should only be called by SetChild/AddChild/RemoveChild functions)
		void ClearParent();
		
		// Sets this node's parent (should only be called by SetChild/AddChild functions)
		void SetParent(FUAFAnimNode* Parent);

		// Internal implementation of FindInterface call
		UE_API void* FindInterfaceImpl(FUAFAnimNodeInterfaceId Id, EUAFAnimNodeSearchMode SearchMove);
#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		UE_API void* FindInterfaceImpl(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeInterfaceCache& Cache, EUAFAnimNodeSearchMode SearchMove);

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG
		UE_API void ValidateInterfaceCaches() const;
#endif
#endif

		// A pointer to this node's parent
		// This pointer is valid if the node is attached to a parent - do not modify directly, always call SetParent/ClearParent
		FUAFAnimNode* Parent = nullptr;

		// An array of children owned by this node
		// Note that children can be nullptr
		TArray<FUAFAnimNodePtr, TInlineAllocator<2>> Children;

		// The AnimOps to perform before and after our children evaluate theirs
		FUAFAnimOp* PreAnimOp = nullptr;
		FUAFAnimOp* PostAnimOp = nullptr;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		// The cluster that contains us, if any
		FUAFAnimNodeClusterHandle ClusterHandle;
#endif

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		// A linked list of registered interface caches
		FUAFAnimNodeInterfaceCache* FirstInterfaceCache = nullptr;
#endif

		// Whether or not this node is a modifier
		bool bIsModifier : 1 = false;

		// Whether or not this node implements AddReferencedObjects(..)
		bool bHasAddReferencedObjects : 1 = false;

		// Whether or not BeginDestroy(..) has been called, the node is destroyed when it is next found on the destruction stack
		bool bHasBegunDestroy : 1 = false;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		// Whether or not this node implements PreUpdate(..)
		bool bHasPreUpdate : 1 = false;

		// Whether or not this node implements PostUpdate(..)
		bool bHasPostUpdate : 1 = false;

		// How often the topology of this node changes
		EUAFAnimNodeChangeRate TopologyChangeRate : 2 = EUAFAnimNodeChangeRate::OnDemand;
#endif

#if DO_CHECK
		// Whether or not InitializeAs<T>(..) has been called
		bool bIsInitialized : 1 = false;

		// Whether or not the last reference was released and we have been queued for destruction
		mutable bool bIsPendingDestroy : 1 = false;

		// Whether or not the base implementation of BeginDestroy(..) has been called, overrides must call it
		bool bHasCalledBaseBeginDestroy : 1 = false;

		// Debug counters used to enforce invariants
		uint32 PreUpdateCounter = 0;
		uint32 PostUpdateCounter = 0;
#endif

		// The number of references currently held on this node
		// We only use 8-bits because we don't expect shared ownership semantics over a high number of nodes
		// We are always created with one reference
		mutable uint8 ReferenceCount = 1;

#if UAF_TRACE_ENABLED
		// mutable so the const GetDebugInstanceId() accessor can lazily allocate the id on first trace access
		mutable uint64 DebugInstanceId = 0;
#endif

		friend UE_API TArray<FUAFAnimOp*> UpdateGraph(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode& RootNode);
		friend FUAFAnimGraphUpdateContext;
		friend FUAFAnimNodePtr;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		friend UE_API TArray<FUAFAnimOp*> UpdateGraphWithClusters(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode& RootNode);
		friend UE_API void DestroyClusters(FUAFAnimNode& RootNode);
		friend struct FUAFAnimNodeCluster;
		friend struct FUAFAnimNodeUpdater;
#endif

		friend class FUAFAnimNodeInterfaceCache;
		friend struct FUAFAnimNodeCloneAccess;
		friend struct FUAFAnimNodeInjectionAccess;
	};

	/**
	 * A bundle of nodes that are created together as one chain, such as a player and the modifiers its creator puts over it.
	 * It allows nodes to self organize in the chain, so a node creator can choose at the point of creation
	 * to defer ordering to the nodes or to handle the per-node logic itself.
	 * Open one with TUAFScopedTypeGuard around their creation. A node type joins from its PostMakeAnimNode.
	 */
	struct FUAFNodeBundleScope
	{
		static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("FUAFNodeBundleScope"));

		// Adds a node of the bundle, which the other nodes of the bundle find by Id. A later node with the same Id takes its place.
		void Add(FUAFAnimNodeInterfaceId Id, const FUAFAnimNodePtr& Node)
		{
			for (TPair<FUAFAnimNodeInterfaceId, FUAFAnimNodePtr>& Entry : Nodes)
			{
				if (Entry.Key == Id)
				{
					Entry.Value = Node;
					return;
				}
			}
			Nodes.Emplace(Id, Node);
		}

		// Returns the node of the bundle that was added under Id, or nullptr.
		FUAFAnimNode* Find(FUAFAnimNodeInterfaceId Id) const
		{
			for (const TPair<FUAFAnimNodeInterfaceId, FUAFAnimNodePtr>& Entry : Nodes)
			{
				if (Entry.Key == Id)
				{
					return Entry.Value.GetReference();
				}
			}
			return nullptr;
		}

	private:
		// A bundle holds one or two of these
		TArray<TPair<FUAFAnimNodeInterfaceId, FUAFAnimNodePtr>, TInlineAllocator<2>> Nodes;
	};

	// Constructs a new anim node of the specified type with the provided arguments and returns a smart pointer to it
	// A node can keep a reference to the desc that it receives, so that desc must outlive the node. For a desc that
	// the caller does not keep, such as a local desc, use MakeAnimNodeWithDesc
	template<class AnimNodeType, typename... ArgTypes>
	FUAFAnimNodePtr MakeAnimNode(FUAFAnimGraphUpdateContext& UpdateContext, ArgTypes&&... Args);

	// Casts an anim node to the specified interface type, returns null if the node doesn't implement it
	template<class InterfaceType> InterfaceType* Cast(FUAFAnimNode* Node);
	template<class InterfaceType> const InterfaceType* Cast(const FUAFAnimNode* Node);

	// Casts an anim node to the specified interface type, asserts if the node doesn't implement it
	template<class InterfaceType> InterfaceType* CastChecked(FUAFAnimNode* Node);
	template<class InterfaceType> const InterfaceType* CastChecked(const FUAFAnimNode* Node);

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline FUAFAnimNode::FUAFAnimNode(FUAFAnimGraphUpdateContext& Context)
	{
	}

	inline FUAFAnimNode::FUAFAnimNode(EForceInit)
	{
#if DO_CHECK
		// There is no update context to initialize against, so satisfy the destructor's invariant here
		bIsInitialized = true;
#endif
	}

	inline FUAFAnimNodeTypeId FUAFAnimNode::GetTypeId() const
	{
		// The base is never cloned directly, so it deliberately has no id of its own
		return FUAFAnimNodeTypeId();
	}

	template<class AnimNodeType>
	inline void FUAFAnimNode::InitializeAs(FUAFAnimGraphUpdateContext& Context)
	{
#if DO_CHECK
		checkf(PreUpdateCounter == 0, TEXT("InitializeAs(..) can only be called during node construction."));
#endif
		
		// cache previous state so we know if we have to replace the old AddReferencedObjects pointer or just add one
		bool bHadAddReferencedObjects = bHasAddReferencedObjects;

		// Cannot use std::same_v with static functions since their signature is the same
		bHasAddReferencedObjects = std::conditional_t<&AnimNodeType::AddReferencedObjects != &FUAFAnimNode::AddReferencedObjects, std::true_type, std::false_type>::value;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		bHasPreUpdate = !std::is_same_v<decltype(&AnimNodeType::PreUpdate), decltype(&FUAFAnimNode::PreUpdate)>;
		bHasPostUpdate = !std::is_same_v<decltype(&AnimNodeType::PostUpdate), decltype(&FUAFAnimNode::PostUpdate)>;
#endif

#if DO_CHECK
		bIsInitialized = true;
#endif

		if (bHasAddReferencedObjects)
		{
			Context.GetGCReferences().RegisterWithGC(this, bHadAddReferencedObjects, &AnimNodeType::AddReferencedObjects);
		}

		// Nodes deriving IUAFNodeComponentCache / IUAFNodeComponentCaches get their cached component pointers resolved once here
		if constexpr (requires (AnimNodeType* Node, FUAFAnimGraphUpdateContext& Ctx) { Node->InitializeComponentCache(Ctx); })
		{
			static_cast<AnimNodeType*>(this)->InitializeComponentCache(Context);
		}
	}

	inline void FUAFAnimNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
	}

#if DO_CHECK
	inline bool FUAFAnimNode::HasPreUpdated() const
	{
		// The counter is updated to match after PreUpdate is called
		return PreUpdateCounter == FUAFAnimGraphUpdateContext::GetCurrentFromTLS()->GetUpdateCounter();
	}

	inline bool FUAFAnimNode::HasPostUpdated() const
	{
		// The counter is updated to match after PostUpdate is called
		return PostUpdateCounter == FUAFAnimGraphUpdateContext::GetCurrentFromTLS()->GetUpdateCounter();
	}

	inline bool FUAFAnimNode::HasUpdatedOnce() const
	{
		return PreUpdateCounter != 0;
	}

	inline bool FUAFAnimNode::IsPreUpdating() const
	{
		// The counter is updated to match after PreUpdate is called, so they are identical during PreUpdate
		FUAFAnimGraphUpdateContext* Context = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
		return Context->CurrentActiveNode == this && PreUpdateCounter == PostUpdateCounter;
	}

	inline bool FUAFAnimNode::IsPostUpdating() const
	{
		// The counter is updated to match after PostUpdate is called, so they are different during PostUpdate
		FUAFAnimGraphUpdateContext* Context = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
		return Context->CurrentActiveNode == this && PreUpdateCounter != PostUpdateCounter;
	}
#endif

	inline const FUAFAnimNodePtr& FUAFAnimNode::GetChildAt(int32 ChildIndex) const
	{
		return Children[ChildIndex];
	}

	inline const FUAFAnimNodePtr& FUAFAnimNode::GetFirstChild() const
	{
		return Children[0];
	}
	
	inline FUAFAnimNode* FUAFAnimNode::GetParent(EUAFAnimNodeSearchMode SearchMode) const
	{
		FUAFAnimNode* AncestorNode = Parent;

		// The mode is a constant at every call site, so the default collapses back down to reading our parent
		if (SearchMode == EUAFAnimNodeSearchMode::StopAtNonModifier)
		{
			while (AncestorNode != nullptr && AncestorNode->bIsModifier)
			{
				AncestorNode = AncestorNode->Parent;
			}
		}

		return AncestorNode;
	}

	inline int32 FUAFAnimNode::GetNumChildren() const
	{
		return Children.Num();
	}

	inline bool FUAFAnimNode::HasChildren() const
	{
		return !Children.IsEmpty();
	}

	inline const TArray<FUAFAnimNodePtr, TInlineAllocator<2>>& FUAFAnimNode::GetChildren() const
	{
		return Children;
	}

	inline void FUAFAnimNode::ReserveChildren(int32 Capacity)
	{
		Children.Reserve(Capacity);
	}

	inline bool FUAFAnimNode::IsModifier() const
	{
		return bIsModifier;
	}

	inline FUAFAnimOp* FUAFAnimNode::GetPreAnimOp()
	{
		return PreAnimOp;
	}

	inline const FUAFAnimOp* FUAFAnimNode::GetPreAnimOp() const
	{
		return PreAnimOp;
	}

	inline void FUAFAnimNode::SetPreAnimOp(FUAFAnimOp* AnimOp)
	{
#if DO_CHECK
		checkf(PreAnimOp == nullptr || !HasPreUpdated(), TEXT("Attempted to set the pre-AnimOp after PreUpdate has been called. The previous AnimOp has already been queued."));
#endif

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		if (ClusterHandle.IsValid() && PreAnimOp != AnimOp)
		{
			FUAFAnimNodeCluster::SetPreAnimOp(*this, AnimOp);
		}
#endif

		PreAnimOp = AnimOp;
	}

	inline FUAFAnimOp* FUAFAnimNode::GetPostAnimOp()
	{
		return PostAnimOp;
	}

	inline const FUAFAnimOp* FUAFAnimNode::GetPostAnimOp() const
	{
		return PostAnimOp;
	}

	inline void FUAFAnimNode::SetPostAnimOp(FUAFAnimOp* AnimOp)
	{
#if DO_CHECK
		checkf(PostAnimOp == nullptr || !HasPostUpdated(), TEXT("Attempted to set the post-AnimOp after PostUpdate has been called. The previous AnimOp has already been queued."));
#endif

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		if (ClusterHandle.IsValid() && PostAnimOp != AnimOp)
		{
			FUAFAnimNodeCluster::SetPostAnimOp(*this, AnimOp);
		}
#endif

		PostAnimOp = AnimOp;
	}

	inline void FUAFAnimNode::SetIsModifier(bool bInIsModifier)
	{
#if DO_CHECK
		checkf(!HasUpdatedOnce(), TEXT("SetIsModifier(..) can only be called during node construction."));
#endif

		bIsModifier = bInIsModifier;
	}

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
	inline void FUAFAnimNode::SetTopologyChangeRate(EUAFAnimNodeChangeRate ChangeRate)
	{
#if DO_CHECK
		checkf(!HasUpdatedOnce(), TEXT("SetTopologyChangeRate(..) can only be called during node construction."));
#endif

		TopologyChangeRate = ChangeRate;
	}
#endif

	template<typename InterfaceType>
	inline InterfaceType* FUAFAnimNode::FindInterface(EUAFAnimNodeSearchMode SearchMode)
	{
		return static_cast<InterfaceType*>(FindInterfaceImpl(InterfaceType::InterfaceId, SearchMode));
	}

	template<typename InterfaceType>
	inline const InterfaceType* FUAFAnimNode::FindInterface(EUAFAnimNodeSearchMode SearchMode) const
	{
		return const_cast<FUAFAnimNode*>(this)->FindInterface<InterfaceType>(SearchMode);
	}

	template<typename InterfaceType>
	inline InterfaceType* FUAFAnimNode::FindInterface(TUAFAnimNodeInterfaceCache<InterfaceType>& Cache, EUAFAnimNodeSearchMode SearchMode)
	{
#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		if (Cache.IsCached(*this)) [[likely]]
		{
			// The cached value should always match. If it doesn't, did you forget an explicit invalidate call?
			checkf(Cache.InterfacePtr == FindInterfaceImpl(InterfaceType::InterfaceId, SearchMode), TEXT("Cached interface is stale and contains the wrong value."));
			return static_cast<InterfaceType*>(Cache.InterfacePtr);
		}

		return static_cast<InterfaceType*>(FindInterfaceImpl(InterfaceType::InterfaceId, Cache, SearchMode));
#else
		return FindInterface<InterfaceType>(SearchMode);
#endif
	}

	template<typename InterfaceType>
	inline const InterfaceType* FUAFAnimNode::FindInterface(TUAFAnimNodeInterfaceCache<InterfaceType>& Cache, EUAFAnimNodeSearchMode SearchMode) const
	{
		return const_cast<FUAFAnimNode*>(this)->FindInterface<InterfaceType>(Cache, SearchMode);
	}

	inline void FUAFAnimNode::AddRef() const
	{
		checkf(ReferenceCount != MAX_uint8, TEXT("Attempting to increment the reference count past 255, this will overflow and lead to failure."));
		ReferenceCount++;
	}

	inline void FUAFAnimNode::Release() const
	{
		if (ReferenceCount-- == 1)
		{
			// The last reference was removed, handle destruction
			const_cast<FUAFAnimNode*>(this)->QueueForDestruction();
		}
	}

	inline void FUAFAnimNode::SetParent(FUAFAnimNode* InParent)
	{
		check(InParent);
		Parent = InParent;
	}

	inline void FUAFAnimNode::ClearParent()
	{
		Parent = nullptr;
	}

	template<class AnimNodeType, typename... ArgTypes>
	inline FUAFAnimNodePtr MakeAnimNode(FUAFAnimGraphUpdateContext& Context, ArgTypes&&... Args)
	{
		// No need to increment the reference, it initializes to 1 already for us
		constexpr bool bAddRef = false;
		FUAFAnimNodePtr Node(new AnimNodeType(Context, Forward<ArgTypes>(Args)...), bAddRef);

		// A node type with a static PostMakeAnimNode finishes its own creation here. It can replace the node, such as by wrapping it.
		if constexpr (requires (FUAFAnimGraphUpdateContext& Ctx, FUAFAnimNodePtr& InOutNode) { AnimNodeType::PostMakeAnimNode(Ctx, InOutNode); })
		{
			AnimNodeType::PostMakeAnimNode(Context, Node);
		}
		return Node;
	}

	template<class InterfaceType>
	inline InterfaceType* Cast(FUAFAnimNode* Node)
	{
		if (!Node)
		{
			return nullptr;
		}

		FUAFAnimNodeVisitorStack VisitorStack;
		void* Result = Node->GetInterface(InterfaceType::InterfaceId, VisitorStack);

		return Result != nullptr ? static_cast<InterfaceType*>(Result) : nullptr;
	}

	template<class InterfaceType>
	inline const InterfaceType* Cast(const FUAFAnimNode* Node)
	{
		return Cast<InterfaceType>(const_cast<FUAFAnimNode*>(Node));
	}

	template<class InterfaceType>
	inline InterfaceType* CastChecked(FUAFAnimNode* Node)
	{
		if (Node == nullptr)
		{
			return nullptr;
		}

		FUAFAnimNodeVisitorStack VisitorStack;
		void* Result = Node->GetInterface(InterfaceType::InterfaceId, VisitorStack);
		checkf(Result != nullptr, TEXT("Attempted to cast an anim node to an interface it does not implement."));

		return Result != nullptr ? static_cast<InterfaceType*>(Result) : nullptr;
	}

	template<class InterfaceType>
	inline const InterfaceType* CastChecked(const FUAFAnimNode* Node)
	{
		return CastChecked<InterfaceType>(const_cast<FUAFAnimNode*>(Node));
	}
}

#undef UE_API
