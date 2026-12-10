// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFBlendOutModifierNode
	 *
	 * Marks the pose it wraps as blending out while its sub-hierarchy updates.
	 *
	 * The blending out flag only carries a meaning when a weight has a direction (e.g. a transition).
	 * Transitions wrap the pose that fades away with this modifier
	 */
	class FUAFBlendOutModifierNode : public FUAFModifierAnimNode
	{
	public:
		// A timed transition clones its source modifier. A derived type must declare its own id, otherwise it
		// inherits this one and clones as this type.
		UAF_DECLARE_ANIMNODE(FUAFBlendOutModifierNode)

		explicit FUAFBlendOutModifierNode(EForceInit) : FUAFModifierAnimNode(ForceInit) {}

		UE_API explicit FUAFBlendOutModifierNode(FUAFAnimGraphUpdateContext& Context);

		// FUAFAnimNode impl
		UE_API virtual void NetSerialize(FUAFNetArchive& NetAr) override;
		UE_API virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;

		// Returns whether or not the pose we wrap is blending out
		[[nodiscard]] bool IsBlendingOut() const;

		// Sets whether or not the pose we wrap is blending out
		// Must be called before we update, our sub-hierarchy reads the flag from the update context
		void SetIsBlendingOut(bool bInIsBlendingOut);

		// Sets the pose we wrap, an invalid pointer clears it
		UE_API void SetWrappedNode(const FUAFAnimNodePtr& Node);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
#endif

	protected:
		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

	private:
		// Whether or not the pose we wrap is blending out
		// Defaults to off so that a user opts in, rather than having to remember to clear it
		bool bIsBlendingOut = false;

		// Whether or not we pushed the flag during our PreUpdate and must pop it during our PostUpdate
		bool bPushedIsBlendingOut = false;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline bool FUAFBlendOutModifierNode::IsBlendingOut() const
	{
		return bIsBlendingOut;
	}

	inline void FUAFBlendOutModifierNode::SetIsBlendingOut(bool bInIsBlendingOut)
	{
		bIsBlendingOut = bInIsBlendingOut;
	}
}

#undef UE_API
