// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFNormalizeAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/Transformers/Normalize.h"

namespace UE::UAF
{
	FUAFNormalizeAnimOp::FUAFNormalizeAnimOp()
		: FUAFAnimOp(1, 1)
	{
		InitializeAs<FUAFNormalizeAnimOp>();
	}

	void FUAFNormalizeAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_Normalize, FColor::Green);

		FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();

		if (!InputRef->Get().IsEmpty())
		{
			Transformers::FNormalize::Apply(Evaluator.GetTransformerMap(), InputRef->GetMutable());
		}
	}
}
