// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFCopyPoseToVariableAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "Graph/VirtualValueBundle_ValueBundle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFCopyPoseToVariableAnimOp)

namespace UE::UAF
{
	FUAFCopyPoseToVariableAnimOp::FUAFCopyPoseToVariableAnimOp()
	: FUAFAnimOp(1, 1)
	{
		InitializeAs<FUAFCopyPoseToVariableAnimOp>();
	}

	void FUAFCopyPoseToVariableAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		if (OutputPose == nullptr)
		{
			return;
		}

		// Peek rather than pop, the pose stays on the stack for whatever consumes this node's output.
		const FPoseValueBundleCoWRef* Top = Evaluator.GetEvaluationStack().Peek();
		if (Top == nullptr)
		{
			OutputPose->SetAsRefPose();
			return;
		}

		// The output bundle owns its copy of the pose, so it stays readable once this pass has ended.
		OutputPose->SetAs<FVirtualValueBundle_ValueBundle>(Top->Get());
	}

	void FUAFCopyPoseToVariableAnimOp::SetOutputPose(FUAFValueBundle* InOutputPose)
	{
		OutputPose = InOutputPose;
	}
}
