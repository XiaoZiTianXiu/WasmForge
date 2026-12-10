// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOpCore/UAFInstancedAnimOpList.h"

#include "EngineLogs.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOpCore/UAFAnimOpListBase.h"
#include "UAF/AnimOps/UAFSkipAnimOp.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFInstancedAnimOpList)

namespace UE::UAF
{
	namespace Private
	{
		static void CollectAnimOps(const TArrayView<const FUAFAnimOp* const>& AnimOps, FUAFInstancedAnimOpList& OutAnimOps)
		{
			for (const FUAFAnimOp* AnimOp : AnimOps)
			{
				const UScriptStruct* AnimOpType = AnimOp->GetStruct();
				if (AnimOpType == FUAFAnimOpListBase::StaticStruct())
				{
					const FUAFAnimOpListBase* AnimOpList = static_cast<const FUAFAnimOpListBase*>(AnimOp);

					TArray<const FUAFAnimOp*> NestedAnimOps;
					AnimOpList->GetAnimOps(NestedAnimOps);

					CollectAnimOps(NestedAnimOps, OutAnimOps);
				}
				else
				{
					OutAnimOps.AnimOps.Add(FInstancedStruct(AnimOpType));
					AnimOpType->CopyScriptStruct(OutAnimOps.AnimOps.Last().GetMutableMemory(), AnimOp);
				}
			}
		}
	}

	FUAFInstancedAnimOpList::FUAFInstancedAnimOpList(const TArray<FUAFAnimOp*>& InAnimOps)
	{
		// A list AnimOp expands into its content, so the index of a top-level AnimOp changes here. Record where each
		// top-level AnimOp starts, so that a skip AnimOp still jumps over the same AnimOps
		const int32 NumTopLevelAnimOps = InAnimOps.Num();

		TArray<int32, TInlineAllocator<64>> FlatStartIndices;
		FlatStartIndices.Reserve(NumTopLevelAnimOps + 1);

		for (const FUAFAnimOp* AnimOp : InAnimOps)
		{
			const int32 FlatStartIndex = AnimOps.Num();
			FlatStartIndices.Add(FlatStartIndex);
			Private::CollectAnimOps(TArrayView<const FUAFAnimOp* const>(&AnimOp, 1), *this);

			// Only a top-level skip jumps. A skip from inside a list AnimOp lands among the top-level entries here,
			// where its count would jump over unrelated AnimOps, so it jumps over nothing instead
			const int32 FirstNestedIndex = AnimOp->IsSkipAnimOp() ? FlatStartIndex + 1 : FlatStartIndex;
			for (int32 FlatIndex = FirstNestedIndex; FlatIndex < AnimOps.Num(); ++FlatIndex)
			{
				if (AnimOps[FlatIndex].GetScriptStruct() == FUAFSkipAnimOp::StaticStruct())
				{
					UE_LOGF(LogAnimation, Warning, "A skip AnimOp is part of a list AnimOp. A skip must be a top-level AnimOp, so its copy jumps over nothing.");
					AnimOps[FlatIndex].GetMutable<FUAFSkipAnimOp>().SetNumAnimOpsToSkip(0);
				}
			}
		}

		FlatStartIndices.Add(AnimOps.Num());

		for (int32 AnimOpIndex = 0; AnimOpIndex < NumTopLevelAnimOps; ++AnimOpIndex)
		{
			if (!InAnimOps[AnimOpIndex]->IsSkipAnimOp())
			{
				continue;
			}

			// A jump past the end ends the evaluation, so it maps to the end of the flat list. The clamp keeps a corrupt
			// count from overflowing the index or jumping backward
			const FUAFSkipAnimOp& SkipAnimOp = static_cast<const FUAFSkipAnimOp&>(*InAnimOps[AnimOpIndex]);
			const int32 TargetIndex = AnimOpIndex + 1 + FMath::Clamp(SkipAnimOp.GetNumAnimOpsToSkip(), 0, NumTopLevelAnimOps - AnimOpIndex - 1);

			FUAFSkipAnimOp& FlatSkipAnimOp = AnimOps[FlatStartIndices[AnimOpIndex]].GetMutable<FUAFSkipAnimOp>();
			FlatSkipAnimOp.SetNumAnimOpsToSkip(FlatStartIndices[TargetIndex] - FlatStartIndices[AnimOpIndex] - 1);
		}
	}
}
