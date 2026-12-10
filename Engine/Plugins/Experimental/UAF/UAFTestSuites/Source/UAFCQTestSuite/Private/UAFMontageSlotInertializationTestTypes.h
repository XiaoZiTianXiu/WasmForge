// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Math/Vector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodes/Montage/UAFMontageInertialTransitionNode.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/Attributes/EngineAttributes.h"

#include "UAFMontageSlotInertializationTestTypes.generated.h"

namespace UE::UAF
{
	// (1 in, 1 out) op that records the translation of the first bone of the pose below it, leaving the pose untouched.
	USTRUCT()
	struct FUAFTestMontageSlotProbeAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFTestMontageSlotProbeAnimOp)

		FUAFTestMontageSlotProbeAnimOp()
			: FUAFAnimOp(1, 1)
		{
			InitializeAs<FUAFTestMontageSlotProbeAnimOp>();
		}

		virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override
		{
			const FPoseValueBundleCoWRef* Top = Evaluator.GetEvaluationStack().Peek();
			const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Top ? Top->Get().FindBoneTransforms() : nullptr;
			if (BoneTransforms != nullptr && BoneTransforms->Num() > 0)
			{
				RecordedTranslations.Add(BoneTransforms->GetValue(FAttributeSetIndex(0)).Value.GetTranslation());
			}
		}

		inline static TArray<FVector> RecordedTranslations;
	};

	struct FUAFTestMontageSlotProbeNode;

	// Desc for the probe below, wrap a montage slot desc in it
	USTRUCT()
	struct FUAFTestMontageSlotProbeNodeDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	// Sits directly above a montage slot and records, per update, whether the slot blends through an inertial transition and the output pose of the slot.
	// The recordings are statics, since the system that owns the probe is only reachable from the test through its component.
	// The system writes them on a worker thread, but World->Tick blocks until the tick groups it runs in have completed.
	// The test only reads and resets them between ticks, so they need no lock.
	struct FUAFTestMontageSlotProbeNode : FUAFModifierAnimNode
	{
		FUAFTestMontageSlotProbeNode(FUAFAnimGraphUpdateContext& Context, const FUAFTestMontageSlotProbeNodeDesc& InData)
			: FUAFModifierAnimNode(Context)
		{
			InitializeAs<FUAFTestMontageSlotProbeNode>(Context);
			InitializeModifier(Context, InData);
			ProbeOp.SetDebugOwner(this);
			SetPostAnimOp(&ProbeOp);
		}

		// The slot rebuilds its tree in its PreUpdate, so by now its child is final for this update
		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			const FUAFAnimNodePtr& SlotNode = GetChild();
			const FUAFAnimNodePtr SlotChild = (SlotNode && SlotNode->HasChildren()) ? SlotNode->GetFirstChild() : FUAFAnimNodePtr();
			RecordedInertialTransitions.Add(Cast<FUAFMontageInertialTransitionNode>(SlotChild) != nullptr);
		}

		static void ResetRecordings()
		{
			RecordedInertialTransitions.Reset();
			FUAFTestMontageSlotProbeAnimOp::RecordedTranslations.Reset();
		}

		inline static TArray<bool> RecordedInertialTransitions;

	private:
		FUAFTestMontageSlotProbeAnimOp ProbeOp;
	};

	inline FUAFAnimNodePtr FUAFTestMontageSlotProbeNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFTestMontageSlotProbeNode>(Context, *this);
	}
}
