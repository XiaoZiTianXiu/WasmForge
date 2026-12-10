// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFNullAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

namespace UE::UAF
{
	namespace Private
	{
		// A global singleton for all Null AnimOps
		static FUAFNullAnimOp GNullAnimOp;
	}

	FUAFNullAnimOp::FUAFNullAnimOp()
		: FUAFAnimOp(0, 1)
	{
		InitializeAs<FUAFNullAnimOp>();
	}

	FUAFNullAnimOp* FUAFNullAnimOp::Get()
	{
		return &Private::GNullAnimOp;
	}

	void FUAFNullAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();

		FPoseValueBundleStack EmptyBundle(AnimOpEvaluationContext.GetNamedSet());
		Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(EmptyBundle)));
	}
}
