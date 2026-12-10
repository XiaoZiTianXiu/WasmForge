// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFStorePoseAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

namespace UE::UAF
{
	FUAFStorePoseAnimOp::FUAFStorePoseAnimOp()
	: FUAFAnimOp(1, 0)
	{
		InitializeAs<FUAFStorePoseAnimOp>();
	}

	void FUAFStorePoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		// Always pop to keep the stack accounting consistent with the (1,0) input/output.
		// If no pose snapshot is set the source is discarded, otherwise its contents are copied into it.
		FPoseValueBundleCoWRef Input = Evaluator.GetEvaluationStack().Pop();

		if (PoseSnapshot)
		{
			PoseSnapshot->SetPose(Input.Get());
		}
		else
		{
			UE_LOGF(LogAnimation, Error, "Tried to store a pose but there was no pose snapshot set, the pose will be popped but not stored.");
		}
	}

	void FUAFStorePoseAnimOp::SetPoseSnapshot(FPoseValueBundleSnapshot* InPoseSnapshot)
	{
		PoseSnapshot = InPoseSnapshot;
	}
}
