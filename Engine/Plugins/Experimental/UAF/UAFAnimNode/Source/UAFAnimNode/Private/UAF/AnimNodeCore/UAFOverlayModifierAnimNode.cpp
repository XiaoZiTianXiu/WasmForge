// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFOverlayModifierAnimNode.h"

#include "AlphaBlend.h"
#include "Animation/AnimTypes.h"
#include "Logging/StructuredLog.h"
#include "Misc/ScopeLock.h"
#include "Misc/TransactionallySafeCriticalSection.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UObject/UObjectBaseUtility.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFOverlayModifierAnimNode)

namespace UE::UAF
{
	namespace Private
	{
#if DO_CHECK
		// Reports a shared data instance whose Curve input type has no attribute label.
		//
		// The report is gated per desc because a graph builds node instances often, including on every
		// transition, so an unguarded log would repeat for as long as the asset stays loaded. One desc
		// is one authoring mistake, so one report says everything an author needs.
		//
		// The gate keys on the address only and never reads it. An unloaded asset can leave an address
		// that a later allocation reuses, which costs one suppressed report and nothing else.
		static void ReportUnsetAlphaAttribute(const FUAFOverlayModifierWeightDesc& Desc, const UObject* HostObject)
		{
			static FTransactionallySafeCriticalSection ReportedDescsMutex;
			static TSet<const FUAFOverlayModifierWeightDesc*> ReportedDescs;

			{
				UE::TScopeLock Lock(ReportedDescsMutex);

				bool bIsAlreadyReported = false;
				ReportedDescs.Add(&Desc, &bIsAlreadyReported);

				if (bIsAlreadyReported)
				{
					return;
				}
			}

			UE_LOGFMT(LogAnimation, Warning, "An overlay modifier uses the Curve alpha input type with an unset float attribute label. The modifier stays inactive. Host Object: [{HostObject}]", GetNameSafe(HostObject));
		}
#endif

#if DO_CHECK
		// The blend consumes the input pose and the modified pose, so the wrapped AnimOp has to leave the
		// evaluation stack at the depth it found it. This measures the net change only, which catches the
		// common mistakes: an AnimOp that consumes its input without producing one, and one that produces
		// without consuming.
		static void ValidateWrappedAnimOp(const FUAFAnimOp* WrappedAnimOp)
		{
			int32 NumStackEntries = 1;
			for (const FUAFAnimOp* AnimOp : FlattenAnimOps(WrappedAnimOp))
			{
				NumStackEntries -= AnimOp->GetNumInputs();
				NumStackEntries += AnimOp->GetNumOutputs();
			}

			ensureMsgf(NumStackEntries == 1,
				TEXT("An overlay modifier can only wrap an AnimOp that consumes one input and produces one output. Found a net change of %d."),
				NumStackEntries - 1);
		}
#endif
	}

	//////////////////////////////////////////////////////////////////////////
	// FUAFOverlayModifierWeight

	void FUAFOverlayModifierWeight::Initialize(FUAFAnimGraphUpdateContext& Context, const FUAFOverlayModifierWeightDesc& Desc)
	{
		// Make a local copy since it mutates every update
		EnableBlend = Desc.BlendSettings;

		AlphaInputType = Desc.AlphaInputType;

		if (IsWeightEvaluationOnly())
		{
			// Resolve the label once. The collection is loaded with the desc and the name never changes,
			// and every caller needs the name during evaluation, where no desc is in hand
			AlphaAttributeName = Desc.AlphaAttribute.LabelReference.FindName();

#if DO_CHECK
			if (AlphaAttributeName.IsNone())
			{
				Private::ReportUnsetAlphaAttribute(Desc, Context.GetHostObject());
			}
#endif
		}
	}

	float FUAFOverlayModifierWeight::Update(FUAFAnimGraphUpdateContext& Context, const FUAFOverlayModifierWeightDesc& Desc)
	{
		if (bIsFirstUpdate)
		{
			// Snap to the target value.
			EnableBlend.Reinitialize();
			bIsFirstUpdate = false;
		}

		FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();

		switch (AlphaInputType)
		{
		case EAnimAlphaInputType::Float:
			Weight = FMath::Clamp(Desc.Alpha.GetValue(VariablesOwner), 0.0f, 1.0f);
			break;

		case EAnimAlphaInputType::Bool:
			// The fade turns the toggle into a ramp over BlendInTime and BlendOutTime
			Weight = EnableBlend.ApplyTo(Desc.bEnabled.GetValue(VariablesOwner), Context.GetDeltaTime());
			break;

		case EAnimAlphaInputType::Curve:
			// Resolve curve at evaluation time. Report full weight so a caller keeps both blend branches alive.
			Weight = 1.0f;
			break;

		default:
			// A new input type must decide what drives the weight. Without a case here the weight would
			// keep its previous value and nothing would report it
			checkNoEntry();
			break;
		}

#if DO_CHECK
		UpdateCounter = Context.GetUpdateCounter();
#endif

		return Weight;
	}

#if DO_CHECK
	bool FUAFOverlayModifierWeight::HasUpdatedThisFrame() const
	{
		const FUAFAnimGraphUpdateContext* Context = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
		return Context != nullptr && UpdateCounter == Context->GetUpdateCounter();
	}
#endif

	//////////////////////////////////////////////////////////////////////////
	// FUAFOverlayModifierAnimNode

	FUAFOverlayModifierAnimNode::FUAFOverlayModifierAnimNode(FUAFAnimGraphUpdateContext& Context, const FUAFOverlayModifierAnimNodeDesc& InDesc)
		: FUAFModifierAnimNode(Context)
		, Desc(InDesc)
	{
		OverlayWeight.Initialize(Context, InDesc);

		// The wrapped AnimOp lands in the middle slot when WrapAnimOp runs. The other two never move,
		// so the view is built once here and stays valid for the lifetime of this node.
		OverlayAnimOps[0] = &DuplicateAnimOp;
		OverlayAnimOps[2] = &BlendAnimOp;
		OverlayAnimOpsView = FUAFAnimOpArrayView::Make(OverlayAnimOps);

		// The weight the fade produces is final: BlendSettings already applied the authored curve, and the
		// float scales the result. FUAFBlendTwoAnimOp runs AlphaToBlendOption on whatever alpha it holds,
		// so anything other than Linear would ease the same weight a second time. See
		// FUAFMontageBlendTransitionNode, which passes Linear for the same reason
		BlendAnimOp.SetBlendOption(EAlphaBlendOption::Linear);

		if (OverlayWeight.IsWeightEvaluationOnly())
		{
			// The blend reads the attribute off input A, the untouched input pose, during evaluation.
			// FPassthroughBlendTrait reads index 0 for the same reason
			static constexpr int8 AlphaSourceInputIndex = 0;
			const FName AlphaAttributeName = OverlayWeight.GetAlphaAttributeName();

			BlendAnimOp.SetInterpolationCurve(AlphaAttributeName, AlphaSourceInputIndex, TFunction<float(float)>());

			if (AlphaAttributeName.IsNone())
			{
				// Initialize reported this. Hold the blend at zero so the modifier stays inactive, rather
				// than rely on the alpha FUAFBlendTwoAnimOp happens to default to: UpdateOverlayWeight
				// never sets one in this mode, because the blend resolves its own alpha
				BlendAnimOp.SetInterpolationAlpha(0.0f);
			}
		}

		DuplicateAnimOp.SetDebugOwner(this);
		BlendAnimOp.SetDebugOwner(this);
		OverlayAnimOpsView.SetDebugOwner(this);

		// Read the weight now: GetOverlayWeight is public, and a node nobody has updated yet should not
		// report zero. It also means the derived constructor installs the chain it keeps, rather than a
		// pass-through that the first PreUpdate replaces
		UpdateOverlayWeight(Context);
	}

	void FUAFOverlayModifierAnimNode::SetPostAnimOp(FUAFAnimOp* AnimOp)
	{
		WrappedAnimOp = AnimOp;

		InstallAnimOpChain();
	}

	void FUAFOverlayModifierAnimNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFModifierAnimNode::PreUpdate(Context);

		UpdateOverlayWeight(Context);

		if (!OverlayWeight.IsWeightEvaluationOnly())
		{
			// Skip the trace in Curve mode. GetWeight reports full weight there, which would read as a
			// modifier at full strength. FUAFBlendTwoAnimOp traces the weight it resolves instead
			UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "OverlayWeight", OverlayWeight.GetWeight());
		}

		// Install unconditionally in case our child changed
		InstallAnimOpChain();
	}

	void* FUAFOverlayModifierAnimNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == FUAFOverlayModifierAnimNode::InterfaceId)
		{
			return this;
		}

		return FUAFModifierAnimNode::GetInterface(Id, VisitorStack);
	}

#if DO_CHECK
	uint32 FUAFOverlayModifierAnimNode::ValidateAnimOps(uint32 NumAnimOpInputs)
	{
		// The updater calls this right after PostUpdate, and hardly anything overrides it, which makes it
		// a safer place for this rule than PostUpdate itself. A derived node that overrides PreUpdate and
		// drops the chained call keeps its construction weight forever, and frame one looks correct, so
		// nothing else would report it.
		ensureMsgf(OverlayWeight.HasUpdatedThisFrame(),
			TEXT("An overlay modifier did not update its weight during this update pass. Call FUAFOverlayModifierAnimNode::PreUpdate from the derived node's PreUpdate."));

		return FUAFModifierAnimNode::ValidateAnimOps(NumAnimOpInputs);
	}
#endif

	void FUAFOverlayModifierAnimNode::UpdateOverlayWeight(FUAFAnimGraphUpdateContext& Context)
	{
		const float NewWeight = OverlayWeight.Update(Context, Desc);

		if (!OverlayWeight.IsWeightEvaluationOnly())
		{
			// Curve leaves the alpha alone: the blend reads the attribute for itself during evaluation
			BlendAnimOp.SetInterpolationAlpha(NewWeight);
		}
	}

	void FUAFOverlayModifierAnimNode::InstallAnimOpChain()
	{
		FUAFAnimNode::SetPostAnimOp(WrapAnimOp(WrappedAnimOp));
	}

	FUAFAnimOp* FUAFOverlayModifierAnimNode::WrapAnimOp(FUAFAnimOp* AnimOp)
	{
		if (AnimOp == nullptr)
		{
			// Nothing to fade. This node already passes its input through
			return nullptr;
		}

		// Curve skips both short-circuits below. Its weight is unknown until evaluation, so the chain has
		// to stand ready with the untouched pose and the modified pose both present
		if (!OverlayWeight.IsWeightEvaluationOnly())
		{
			const float Weight = OverlayWeight.GetWeight();

			if (FAnimWeight::IsFullWeight(Weight))
			{
				// The modified pose is the output, so the duplicate and the blend would cancel out
				return AnimOp;
			}

			if (!FAnimWeight::IsRelevant(Weight) && Desc.DisabledMode == EUAFOverlayDisabledMode::SkipAnimOp)
			{
				// The input pose is the output. Skipping the chain also skips the wrapped AnimOp
				return nullptr;
			}
		}

#if DO_CHECK
		Private::ValidateWrappedAnimOp(AnimOp);
#endif

		OverlayAnimOps[1] = AnimOp;

		return &OverlayAnimOpsView;
	}
}
