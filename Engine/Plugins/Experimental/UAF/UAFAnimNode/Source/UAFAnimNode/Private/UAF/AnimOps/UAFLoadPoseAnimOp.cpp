// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFLoadPoseAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

namespace UE::UAF
{
	FUAFLoadPoseAnimOp::FUAFLoadPoseAnimOp()
	: FUAFAnimOp(0, 1)
	{
		InitializeAs<FUAFLoadPoseAnimOp>();
	}

	void FUAFLoadPoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();

		// GetPose reports empty itself if we were captured against a schema other than the one we're currently evaluating with.
		TNonNullPtr<const UUAFAttributeSchema> CurrentSchema = AnimOpEvaluationContext.GetNamedSet().GetAttributeSchema();
		const FPoseValueBundle* Pose = PoseSnapshot ? PoseSnapshot->GetPose(CurrentSchema) : nullptr;

		// Empty bundles should never be Immutable so only push Immutable pose if we are non-empty
		if (Pose && !Pose->IsEmpty())
		{
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeImmutable(Pose));
		}
		else
		{
			FPoseValueBundleStack EmptyBundle(AnimOpEvaluationContext.GetNamedSet());
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(EmptyBundle)));
		}
	}

	void FUAFLoadPoseAnimOp::SetPoseSnapshot(const FPoseValueBundleSnapshot* InPoseSnapshot)
	{
		PoseSnapshot = InPoseSnapshot;
	}
}
