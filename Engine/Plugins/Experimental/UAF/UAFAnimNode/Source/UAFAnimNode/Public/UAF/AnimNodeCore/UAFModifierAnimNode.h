// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	struct FUAFAnimNodeDesc;
	struct FUAFModifierAnimNodeDesc;

	/**
	 * FUAFModifierAnimNode
	 *
	 * Base struct for modifier anim node instance data. Modifiers have a single child that they wrap.
	 *
	 * A modifier always holds a child once InitializeModifier has run.
	 * If none is provided, a FUAFNullPoseNode is used instead.
	 */
	struct FUAFModifierAnimNode : public FUAFAnimNode
	{
		// Deliberately no id of its own: every derived type would inherit it and name itself a plain modifier.
		// Still flags itself a modifier as the context constructor does, or a clone would stop every
		// StopAtNonModifier search, and a transition nested under a source modifier would notify itself.
		explicit FUAFModifierAnimNode(EForceInit)
			: FUAFAnimNode(ForceInit)
		{
			SetIsModifier(true);
		}

		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("FUAFModifierAnimNode"));

		// Returns the modifier child
		const FUAFAnimNodePtr& GetChild() const;

	protected:
		UE_API explicit FUAFModifierAnimNode(FUAFAnimGraphUpdateContext& Context);

		// Initializes the modifier with the specified child.
		// Child is optional. Pass a child when the caller has already built it, such as when a factory wraps an asset.
		// The specified child takes priority over the Input in the description. Do not set both values.
		UE_API void InitializeModifier(FUAFAnimGraphUpdateContext& Context, const FUAFModifierAnimNodeDesc& ModifierData, const FUAFAnimNodePtr& Child = nullptr);
		UE_API void InitializeModifier(FUAFAnimGraphUpdateContext& Context, const TInstancedStruct<FUAFAnimNodeDesc>& ChildDesc, const FUAFAnimNodePtr& Child = nullptr);
		UE_API void InitializeModifier(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child);

		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;

		// Set the child for this modifier
		// A null value installs the null pose node, so the modifier keeps a pose for its AnimOps to consume
		UE_API void SetChild(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& NewChild);

		// Empties the child slot, leaving the modifier with no pose to wrap
		// Only for a modifier that leaves the graph before the next update, such as one its owner detaches or
		// destroys. A modifier that stays in the graph must use SetChild instead, so its AnimOp always reads a pose.
		UE_API void ClearChild();

	private:
		// Lets the notify injection site call SetChild and ClearChild after construction.
		// It removes modifiers from a live chain, so the modifier above the removed one takes a new child.
		// It is the only caller that changes a child slot it does not own.
		friend struct FUAFAnimNodeInjectionAccess;

		// Hide base implementation in favor of a simpler API
		using FUAFAnimNode::GetChildAt;
		using FUAFAnimNode::GetFirstChild;
		using FUAFAnimNode::SetChildAt;
		using FUAFAnimNode::AddChild;
		using FUAFAnimNode::RemoveChild;
		using FUAFAnimNode::RemoveChildAt;
		using FUAFAnimNode::ReplaceChildren;
		using FUAFAnimNode::ResetChildren;
		using FUAFAnimNode::ReserveChildren;
		using FUAFAnimNode::HasChildren;
		using FUAFAnimNode::GetChildren;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline const FUAFAnimNodePtr& FUAFModifierAnimNode::GetChild() const
	{
		return GetFirstChild();
	}
}

#undef UE_API
