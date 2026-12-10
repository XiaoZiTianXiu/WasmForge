// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFPushPoseFromVariableAnimOp.h"

#include "Graph/AnimNext_LODPose.h"
#include "UAF/ValueRuntime/InteropUtils.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UAF/ValueRuntime/ValueSpace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFPushPoseFromVariableAnimOp)

namespace UE::UAF
{
	FUAFPushPoseFromVariableAnimOp::FUAFPushPoseFromVariableAnimOp()
	: FUAFAnimOp(0, 1)
	{
		InitializeAs<FUAFPushPoseFromVariableAnimOp>();
	}

	void FUAFPushPoseFromVariableAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		const FUAFAnimOpValueEvaluationContext& EvaluationContext = Evaluator.GetActiveEvaluationContext();
		const FNamedSetSchema& NamedSet = EvaluationContext.GetNamedSet();

		if (CachedPoseSnapshot)
		{
			const FPoseValueBundle* CapturedPose = CachedPoseSnapshot->GetPose(NamedSet.GetAttributeSchema());
			if (CapturedPose != nullptr && !CapturedPose->IsEmpty())
			{
				if (ensureMsgf(&CapturedPose->GetNamedSet() == &NamedSet,
					TEXT("Pose variable was captured against named set '%s' but is being pushed while evaluating '%s'. Falling back to reference pose instead."),
					*CapturedPose->GetNamedSet().GetName().ToString(), *NamedSet.GetName().ToString()))
				{
					Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeImmutable(CapturedPose));
					return;
				}
			}
		}

		// Legacy LOD pose path. The pose is converted into a bundle this op owns, so it cannot be pushed by reference. 
		// The assumption is that the pose written into the variable comes from the same skeleton therefore the pose is converted as-is rather than going through retargeting.
		// Otherwise, use UseExternalPoseAnimOp.
		if (CachedLODPose != nullptr && CachedLODPose->LODPose.IsValid())
		{
			const FReferencePose& SourceRefPose = CachedLODPose->LODPose.GetRefPose();
			if (ensureMsgf(SourceRefPose.GetSkeletonAsset() == EvaluationContext.GetSkeleton(),
				TEXT("Pose variable holds a LOD pose authored on skeleton '%s' but is being pushed while evaluating '%s'. Use Use External Pose for poses that may need retargeting. Falling back to reference pose instead."),
				*GetNameSafe(SourceRefPose.GetSkeletonAsset()), *GetNameSafe(EvaluationContext.GetSkeleton())))
			{
				FPoseValueBundleStack ConvertedBundle(NamedSet);
				ConvertedBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

				ConvertBones(CachedLODPose->LODPose, ConvertedBundle);
				ConvertCurves(CachedLODPose->Curves, ConvertedBundle);

				Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(ConvertedBundle)));
				return;
			}
		}

		// Fallback, push an empty bundle (reference pose)
		FPoseValueBundleStack EmptyBundle(NamedSet);
		Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(EmptyBundle)));
	}

	void FUAFPushPoseFromVariableAnimOp::SetCachedPoseSnapshot(const FPoseValueBundleSnapshot* InPoseSnapshot)
	{
		CachedPoseSnapshot = InPoseSnapshot;
	}

	void FUAFPushPoseFromVariableAnimOp::SetCachedLODPose(const FAnimNextGraphLODPose* InLODPose)
	{
		CachedLODPose = InLODPose;
	}

	void FUAFPushPoseFromVariableAnimOp::ClearCachedPose()
	{
		CachedPoseSnapshot = nullptr;
		CachedLODPose = nullptr;
	}
}
