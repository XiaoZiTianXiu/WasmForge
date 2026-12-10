// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFPopPoseAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

namespace UE::UAF
{
	FUAFPopPoseAnimOp::FUAFPopPoseAnimOp()
	: FUAFAnimOp(1,0)
	{
		InitializeAs<FUAFPopPoseAnimOp>();
	}

	void FUAFPopPoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		(void)Evaluator.GetEvaluationStack().Pop();
	}
}
