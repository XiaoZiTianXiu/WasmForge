// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

namespace UE::UAF
{
	FUAFDuplicatePoseAnimOp::FUAFDuplicatePoseAnimOp()
	: FUAFAnimOp(1,2)
	{
		InitializeAs<FUAFDuplicatePoseAnimOp>();
	}

	void FUAFDuplicatePoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		if (const FPoseValueBundleCoWRef* Top = Evaluator.GetEvaluationStack().Peek())
		{
			// A deep copy is required here: a shallow copy would alias the entry below and both would be
			// handed to downstream ops as independent inputs, letting a write through one corrupt the other.
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeCopy(*Top));
		}
	}
}
