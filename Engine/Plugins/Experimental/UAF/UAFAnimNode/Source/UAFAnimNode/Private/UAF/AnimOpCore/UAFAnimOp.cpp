// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "ObjectTrace.h"

#if DO_CHECK
#include "UAF/AnimOpCore/UAFAnimOpListBase.h"
#endif

namespace UE::UAF
{

	FUAFAnimOp::FUAFAnimOp(uint8 InNumInputs, uint8 InNumOutputs)
		: NumInputs(InNumInputs)
		, NumOutputs(InNumOutputs)
	{
	}

	FUAFAnimOp::~FUAFAnimOp()
	{
#if DO_CHECK
		checkf(bIsInitialized, TEXT("Attempting to destroy an anim op that was not initialized. Did you forget to call InitializeAs?"));
#endif
	}

	void FUAFAnimOp::NetSerialize(FArchive& Ar)
	{
	}

	void FUAFAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		// Don't inline to ensure that we have a unique branch target for derived types that don't override this
	}

	void FUAFAnimOp::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		// Don't inline to ensure that we have a unique branch target for derived types that don't override this
	}

	void FUAFAnimOp::EvaluateSynchronization(FUAFAnimOpSyncEvaluator& Evaluator)
	{
		// Don't inline to ensure that we have a unique branch target for derived types that don't override this
	}

#if DO_CHECK
	TArray<const FUAFAnimOp*> FlattenAnimOps(const FUAFAnimOp* RootAnimOp)
	{
		TArray<const FUAFAnimOp*> AnimOps;
		AnimOps.Add(RootAnimOp);

		for (int32 AnimOpIndex = 0; AnimOpIndex < AnimOps.Num(); ++AnimOpIndex)
		{
			const FUAFAnimOp* AnimOp = AnimOps[AnimOpIndex];

			if (AnimOp->GetStruct() == FUAFAnimOpListBase::StaticStruct())
			{
				// Remove our list AnimOp and replace it with its content
				AnimOps.RemoveAt(AnimOpIndex, EAllowShrinking::No);

				const FUAFAnimOpListBase* AnimOpList = static_cast<const FUAFAnimOpListBase*>(AnimOp);

				TArray<const FUAFAnimOp*> NestedAnimOps;
				AnimOpList->GetAnimOps(NestedAnimOps);

				// Insert our new AnimOps where the old one was
				AnimOps.Insert(NestedAnimOps, AnimOpIndex);

				// Fixup our index so we process the AnimOps we just inserted
				AnimOpIndex--;
			}
		}

		return AnimOps;
	}
#endif
	
	uint64 FUAFAnimOp::GetDebugInstanceId() const
	{
#if UAF_TRACE_ENABLED
		if (DebugInstanceId == 0)
		{
			DebugInstanceId = FObjectTrace::AllocateInstanceId();
		}

		return DebugInstanceId;
#else
		return 0;
#endif
	}

}
