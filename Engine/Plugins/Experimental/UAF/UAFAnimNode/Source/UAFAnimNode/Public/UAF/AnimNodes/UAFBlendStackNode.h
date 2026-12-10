// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/IUAFTransitionContainerNode.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"

#include "UAFBlendStackNode.generated.h"

namespace UE::UAF
{
	
UENUM()
enum class EBlendStackEvaluationFrequency : uint8
{
	// Create a Node Instance of the appropriate child at creation time
	OnCreate,
	// Check the inputs every frame, and when the child node should change, transition to the appropriate child node
	OnUpdate
};

// FUAFBlend
// Helper node for handling Transitions
// - Handles Transition Pruning
// - Ensures there is a single child
// - Generates a null pose if that child is null
//
// Users can either:
// - Subclass this node, and implement the Update function
// - Compose a node using this node as a child

	
class FUAFBlendStackNode : public FUAFAnimNode, public IUAFTransitionContainerNode
{
public:
	// Deliberately no id of its own: a derived type that does not declare one would inherit it and be taken
	// for a type that supports snapshots (e.g. by TUAFAnimNodeDescContainer)
	explicit FUAFBlendStackNode(EForceInit) : FUAFAnimNode(ForceInit) {}
	UAFANIMNODE_API FUAFBlendStackNode(FUAFAnimGraphUpdateContext& Context);

	// FAnimNode
	UAFANIMNODE_API virtual void NetSerialize(FUAFNetArchive& NetAr) override;
	UAFANIMNODE_API virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;
	UAFANIMNODE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
	UAFANIMNODE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;

	// IUAFTransitionContainerNode interface
	UAFANIMNODE_API virtual void NotifyTransitionComplete(const IUAFTransitionNode& TransitionNode) override;

	// Trigger blend to new node instance
	UAFANIMNODE_API void TransitionTo(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode* TargetNodeData, const FUAFTransitionDesc* TransitionData = nullptr);

	// returns true if the BlendStack has a valid child node
	bool HasValidChild() const;
		
#if UAF_TRACE_ENABLED
		UAFANIMNODE_API virtual FString GetDebugName() const override;
		UAFANIMNODE_API virtual UStruct* GetDebugStruct() const override;
#endif

protected:
	const FUAFAnimNodePtr& GetChild() const;
	FUAFAnimNodePtr ReleaseChild();
	void SetChild(const FUAFAnimNodePtr& NewChild);

	// if there is no valid child, add a Null Pose Op, if there is a valid child set ChildAnimOp
	// ChildAnimOp lets a derived type modify the pose of its child, it must consume a single input
	UAFANIMNODE_API void ValidateSingleChild(FUAFAnimOp* ChildAnimOp = nullptr);

	// if the contained blend finished last update, replace it with it's target node
	UAFANIMNODE_API void PruneTransitions();

private:

	// force subclasses to use GetChild/SetChild/ReleaseChild
	using FUAFAnimNode::GetChildAt;
	using FUAFAnimNode::GetFirstChild;
	using FUAFAnimNode::SetChildAt;
	using FUAFAnimNode::AddChild;
	
	bool bTransitionCompleted = false;
};

inline bool FUAFBlendStackNode::HasValidChild() const
{
	return GetFirstChild() != nullptr;
}
	
inline const FUAFAnimNodePtr& FUAFBlendStackNode::GetChild() const
{
	return GetFirstChild();
}
		
inline FUAFAnimNodePtr FUAFBlendStackNode::ReleaseChild()
{
	FUAFAnimNodePtr Child = GetFirstChild();
	SetChildAt(0, nullptr);
	return Child;
}
	
inline void FUAFBlendStackNode::SetChild(const FUAFAnimNodePtr& NewChild)
{
	ensure(!GetChild().IsValid());
	SetChildAt(0, NewChild);
}

}
