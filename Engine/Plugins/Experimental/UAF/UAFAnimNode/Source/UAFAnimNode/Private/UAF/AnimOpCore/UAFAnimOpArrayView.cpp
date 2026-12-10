// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimNodeCore/UAFAnimStructDebugProperties.h"
#include "ObjectTrace.h"

namespace UE::UAF
{
	void FUAFAnimOpArrayView::GetAnimOps(TAdderRef<const FUAFAnimOp*> OutAnimOps) const
	{
		for (const FUAFAnimOp* AnimOp : AnimOps)
		{
			// We allow null entries in an array view but they are unlikely and best avoided when possible
			if (AnimOp == nullptr) [[unlikely]]
			{
				continue;
			}

			OutAnimOps.Add(AnimOp);
		}
	}

	void FUAFAnimOpArrayView::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		TUAFStack<FPoseValueBundleCoWRef>& EvaluationStack = Evaluator.GetEvaluationStack();

		for (FUAFAnimOp* AnimOp : AnimOps)
		{
			// We allow null entries in an array view but they are unlikely and best avoided when possible
			if (AnimOp == nullptr) [[unlikely]]
			{
				continue;
			}

			// A skip counts top-level entries, which a view does not have
			checkf(!AnimOp->IsSkipAnimOp(), TEXT("A skip AnimOp cannot be part of an array view, it must be a top-level AnimOp."));

			if (EvaluationStack.Num() < AnimOp->GetNumInputs()) [[unlikely]]
			{
				UE_LOGF(LogAnimation, Warning, "Too few inputs provided, AnimOp will be skipped.");
				continue;
			}

			AnimOp->EvaluateValues(Evaluator);

#if UE_UAF_VALIDATE_MAPPED_VALUES
			Evaluator.ValidateAnimOpOutput(*AnimOp);
#endif
		}

#if UAF_TRACE_ENABLED
		// trace child op references
		if (UE_TRACE_CHANNELEXPR_IS_ENABLED(UAFChannel))
		{
			int Index = 0;
			for (const FUAFAnimOp* AnimOp : AnimOps)
			{
				if (AnimOp)
				{
					UScriptStruct* Struct = const_cast<UScriptStruct*>(AnimOp->GetStruct());
					TRACE_INSTANCE(Evaluator.GetHostObject(), AnimOp->GetDebugInstanceId(), Evaluator.DebugContext.OuterGraphId, Struct, Struct->GetName());
				
					FUAFAnimStructDebugProperties OpRef;
					OpRef.Id = AnimOp->GetDebugInstanceId();
					OpRef.GraphInstanceId = Evaluator.DebugContext.OuterGraphId;
					UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), FName("Op",Index), FStructView::Make(OpRef));
					Index++;
				}
			}
		}
#endif
	}

	void FUAFAnimOpArrayView::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		for (FUAFAnimOp* AnimOp : AnimOps)
		{
			// We allow null entries in an array view but they are unlikely and best avoided when possible
			if (AnimOp == nullptr) [[unlikely]]
			{
				continue;
			}

			// A skip counts top-level entries, which a view does not have
			checkf(!AnimOp->IsSkipAnimOp(), TEXT("A skip AnimOp cannot be part of an array view, it must be a top-level AnimOp."));

			if (!AnimOp->HasEvaluateNotifies()) [[likely]]
			{
				// We skip AnimOps that don't implement EvaluateNotifies since most of them don't
				continue;
			}

			AnimOp->EvaluateNotifies(Evaluator);
		}
	}

	void FUAFAnimOpArrayView::EvaluateSynchronization(FUAFAnimOpSyncEvaluator& Evaluator)
	{
		for (FUAFAnimOp* AnimOp : AnimOps)
		{
			// We allow null entries in an array view but they are unlikely and best avoided when possible
			if (AnimOp == nullptr) [[unlikely]]
			{
				continue;
			}

			// A skip counts top-level entries, which a view does not have
			checkf(!AnimOp->IsSkipAnimOp(), TEXT("A skip AnimOp cannot be part of an array view, it must be a top-level AnimOp."));

			AnimOp->EvaluateSynchronization(Evaluator);
		}
	}
}
