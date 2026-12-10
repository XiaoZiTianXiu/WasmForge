// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/InputScaleBias.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"

#include "UAFOverlayModifierAnimNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Selects what an overlay modifier does with the AnimOp it wraps once the overlay weight reaches zero
	UENUM()
	enum class EUAFOverlayDisabledMode : uint8
	{
		// Skip the wrapped AnimOp. The input pose passes through and the AnimOp costs nothing
		SkipAnimOp,

		// Run the wrapped AnimOp and discard its result
		// Use this when the AnimOp holds state that must stay current while the overlay is faded out
		EvaluateAndDiscard,
	};

	/**
	 * FUAFOverlayModifierWeightDesc
	 *
	 * Shared data for a modifier that fades its own effect in and out.
	 *
	 * A node that applies the weight itself derives from this and holds a FUAFOverlayModifierWeight.
	 * See FUAFSteeringNode for an example. A node that wants the weight applied as a pose blend derives from
	 * FUAFOverlayModifierAnimNodeDesc instead, which adds the settings that only a blend can honor.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFOverlayModifierWeightDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		// Selects what drives the overlay weight. Only the matching property below is read
		UPROPERTY(EditAnywhere, Category = Properties)
		EAnimAlphaInputType AlphaInputType = EAnimAlphaInputType::Float;

		// Scales the modifier contribution
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode, EditCondition = "AlphaInputType == EAnimAlphaInputType::Float", EditConditionHides))
		FBindableFloat Alpha = 1.0f;

		// Toggles the modifier. A change fades the modifier in or out over BlendSettings
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode, DisplayName = "Enabled", EditCondition = "AlphaInputType == EAnimAlphaInputType::Bool", EditConditionHides))
		FBindableBool bEnabled = true;

		// Controls the fade in and the fade out that follow bEnabled, including the curve they follow
		// This is the only easing the overlay applies. The weight it produces reaches the modifier
		// unchanged, so every node reading it applies the same strength
		UPROPERTY(EditAnywhere, Category = Properties, meta = (EditCondition = "AlphaInputType == EAnimAlphaInputType::Bool", EditConditionHides))
		FInputAlphaBoolBlend BlendSettings;

		// Float attribute that drives the weight. The attribute lives on the pose, so the value is only
		// readable during evaluation. FUAFOverlayModifierAnimNode lets the blend read it. A node that
		// applies the weight itself has to read it in its own AnimOp, as FUAFSteeringNode does.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (HideSubPins, EditCondition = "AlphaInputType == EAnimAlphaInputType::Curve", EditConditionHides))
		FUAFFloatLabelBinding AlphaAttribute;
	};

	/**
	 * FUAFOverlayModifierAnimNodeDesc
	 *
	 * Shared data for a modifier that fades its effect in and out through a pose blend, which is what
	 * FUAFOverlayModifierAnimNode does.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFOverlayModifierAnimNodeDesc : public FUAFOverlayModifierWeightDesc
	{
		GENERATED_BODY()

		// Selects what happens to the wrapped AnimOp once the weight reaches zero
		UPROPERTY(EditAnywhere, Category = Properties, meta = (EditCondition = "AlphaInputType != EAnimAlphaInputType::Curve", EditConditionHides))
		EUAFOverlayDisabledMode DisabledMode = EUAFOverlayDisabledMode::SkipAnimOp;
	};

	/**
	 * FUAFOverlayModifierWeight
	 *
	 * The fade state of an overlay modifier. It reads the desc every update and produces the weight.
	 */
	struct FUAFOverlayModifierWeight
	{
		// Copies the authored settings out of the desc and resolves the alpha attribute label.
		// Call once, before the first Update
		// Reports an unset label that the Curve input type needs, once per shared data instance
		UE_API void Initialize(FUAFAnimGraphUpdateContext& Context, const FUAFOverlayModifierWeightDesc& Desc);

		// Reads the bindable values and advances the fade. Call once per update
		// Returns the new weight, which is final: a caller applies it without easing it again
		UE_API float Update(FUAFAnimGraphUpdateContext& Context, const FUAFOverlayModifierWeightDesc& Desc);

		// Returns the weight computed by the last Update
		[[nodiscard]] float GetWeight() const;

		// Returns whether the weight can only be resolved during the evaluation phase (bound to a curve)
		// GetWeight then reports full weight, so a caller has to keep both blend branches alive
		[[nodiscard]] bool IsWeightEvaluationOnly() const;

		// Returns the float attribute that drives the weight, resolved once by Initialize
		// None unless the Curve input type is in use, and also None when nobody named an attribute.
		// A caller treats None as zero weight
		[[nodiscard]] FName GetAlphaAttributeName() const;

#if DO_CHECK
		// Returns whether Update ran during the update pass that is current on this thread.
		// A node created during an update pass reports true for that pass without a call of its own,
		// because its constructor ran Update inside the same pass
		[[nodiscard]] UE_API bool HasUpdatedThisFrame() const;
#endif

	private:
		// Our own copy of the authored settings, because ApplyTo writes instance state
		FInputAlphaBoolBlend EnableBlend;

		// Copied from the desc, so IsWeightEvaluationOnly needs no desc to answer
		EAnimAlphaInputType AlphaInputType = EAnimAlphaInputType::Float;

		// Resolved once, because the label collection is loaded with the desc and the name never changes
		FName AlphaAttributeName;

		float Weight = 0.0f;

		// Cleared by the first Update, which snaps the fade to its target instead of blending towards it
		bool bIsFirstUpdate = true;

#if DO_CHECK
		// The update pass that last ran Update. Zero means Update has never run
		uint32 UpdateCounter = 0;
#endif
	};

	/**
	 * FUAFOverlayModifierAnimNode
	 *
	 * Base struct for a modifier anim node that fades its effect in and out using a full pose blend.
	 *
	 * A derived node sets its AnimOp through SetPostAnimOp as any other node does. This class intercepts
	 * that call and installs one of three things, depending on the overlay weight:
	 *
	 *     weight 1        the AnimOp on its own, because a duplicate and a blend would cancel out
	 *     weight 0        nothing, which makes this node a pass-through
	 *     in between      a chain of duplicate, the AnimOp, and a blend of the two poses
	 *
	 * The wrapped AnimOp must consume one input and produce one output, because the blend needs both the
	 * untouched input pose and the modified pose. Wrapping FUAFNullAnimOp, for example, does not work.
	 *
	 * A derived node must call PreUpdate on this class. The install happens there, so that a SetChild call
	 * earlier in the frame cannot leave a stale chain behind. A checked build reports a missing call.
	 */
	struct FUAFOverlayModifierAnimNode : public FUAFModifierAnimNode
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("FUAFOverlayModifierAnimNode"));

		// Returns the overlay weight computed by the last update
		// Unset when the Curve input type defers the weight to evaluation: the attribute lives on the
		// pose, so no weight exists at update time and the blend resolves one for itself
		[[nodiscard]] TOptional<float> GetOverlayWeight() const;

		// Returns the AnimOp this node set, before the overlay wrapped it
		// Hides FUAFAnimNode::GetPostAnimOp, which would otherwise report the overlay chain and break the
		// common `if (GetPostAnimOp() != &MyOp)` idiom
		// This reports what the node asked for, not what the graph runs. A non-null result says nothing
		// about whether the overlay currently applies that AnimOp: at zero weight with SkipAnimOp the
		// graph runs nothing while this still holds the AnimOp. Read GetOverlayWeight for the strength
		[[nodiscard]] FUAFAnimOp* GetPostAnimOp();
		[[nodiscard]] const FUAFAnimOp* GetPostAnimOp() const;

	protected:
		UE_API FUAFOverlayModifierAnimNode(FUAFAnimGraphUpdateContext& Context, const FUAFOverlayModifierAnimNodeDesc& InDesc);

		// Stores the AnimOp to overlay, then installs the chain for the current weight
		// Hides FUAFAnimNode::SetPostAnimOp so a derived node needs no knowledge of the overlay
		UE_API void SetPostAnimOp(FUAFAnimOp* AnimOp);

		// Returns the shared data this node was built from
		[[nodiscard]] const FUAFOverlayModifierAnimNodeDesc& GetOverlayDesc() const;

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;

#if DO_CHECK
		UE_API virtual uint32 ValidateAnimOps(uint32 NumAnimOpInputs) override;
#endif

	private:
		// Advances the fade and hands the new weight to the blend
		void UpdateOverlayWeight(FUAFAnimGraphUpdateContext& Context);

		// Installs the AnimOp that the graph runs for the current weight
		void InstallAnimOpChain();

		/**
		 * Returns the AnimOp to install for the current weight.
		 *
		 * At full weight the wrapped AnimOp comes back unchanged, because the duplicate and the blend
		 * would cancel out. At zero weight with SkipAnimOp the result is nullptr, which makes this node
		 * a pass-through. Otherwise the result is the chain: duplicate, wrapped, blend.
		 */
		[[nodiscard]] FUAFAnimOp* WrapAnimOp(FUAFAnimOp* AnimOp);

		// Shared data, which outlives every node instance built from it
		const FUAFOverlayModifierAnimNodeDesc& Desc;

		// Produces the weight the blend applies
		FUAFOverlayModifierWeight OverlayWeight;

		// Copies the input pose so the wrapped AnimOp has a scratch pose to modify
		FUAFDuplicatePoseAnimOp DuplicateAnimOp;

		// Interpolates the untouched input pose towards the modified pose
		FUAFBlendTwoAnimOp BlendAnimOp;

		// Stable storage behind OverlayAnimOpsView. Order: duplicate, wrapped, blend
		// FUAFAnimNode is non-copyable, so the view can point at our own members
		FUAFAnimOp* OverlayAnimOps[3] = {};
		FUAFAnimOpArrayView OverlayAnimOpsView;

		// The AnimOp the derived node last set, before wrapping. Null until it sets one, and never
		// cleared after that. Whether this node currently passes its input through is a property of the
		// installed post-AnimOp, not of this member
		FUAFAnimOp* WrappedAnimOp = nullptr;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline float FUAFOverlayModifierWeight::GetWeight() const
	{
		return Weight;
	}

	inline bool FUAFOverlayModifierWeight::IsWeightEvaluationOnly() const
	{
		return AlphaInputType == EAnimAlphaInputType::Curve;
	}

	inline FName FUAFOverlayModifierWeight::GetAlphaAttributeName() const
	{
		return AlphaAttributeName;
	}

	inline TOptional<float> FUAFOverlayModifierAnimNode::GetOverlayWeight() const
	{
		if (OverlayWeight.IsWeightEvaluationOnly())
		{
			return TOptional<float>();
		}

		return OverlayWeight.GetWeight();
	}

	inline FUAFAnimOp* FUAFOverlayModifierAnimNode::GetPostAnimOp()
	{
		return WrappedAnimOp;
	}

	inline const FUAFAnimOp* FUAFOverlayModifierAnimNode::GetPostAnimOp() const
	{
		return WrappedAnimOp;
	}

	inline const FUAFOverlayModifierAnimNodeDesc& FUAFOverlayModifierAnimNode::GetOverlayDesc() const
	{
		return Desc;
	}
}

#undef UE_API
