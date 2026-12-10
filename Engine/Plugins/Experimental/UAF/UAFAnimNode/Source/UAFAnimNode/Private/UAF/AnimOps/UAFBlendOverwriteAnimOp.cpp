// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFBlendOverwriteAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/Transformers/Overwrite.h"

namespace UE::UAF
{
	FUAFBlendOverwriteAnimOp::FUAFBlendOverwriteAnimOp()
		: FUAFAnimOp(1, 1)
	{
		InitializeAs<FUAFBlendOverwriteAnimOp>();
	}

	void FUAFBlendOverwriteAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_BlendOverwrite, FColor::Blue);

		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ScaleFactor", ScaleFactor);

		FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
		FPoseValueBundle& Input = InputRef->GetMutable();

		// We cannot scale an empty input, let the next AnimOp handle it
		if (!Input.IsEmpty())
		{
			// Overwrite in place
			Transformers::FOverwrite::Apply(Evaluator.GetTransformerMap(), Input, ScaleFactor, Input);
		}
	}
}
