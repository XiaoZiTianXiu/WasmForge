// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFSkipAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFSkipAnimOp
	 *
	 * Makes an evaluation of a top-level AnimOp list jump over the next NumAnimOpsToSkip AnimOps of that list.
	 * It consumes and produces nothing. The jumped AnimOps do not run, so the net effect of the jumped range must
	 * come from the AnimOps that run in its place.
	 *
	 * A node uses it to keep a sub-hierarchy current without the cost of its AnimOps. The node reads
	 * FUAFAnimGraphUpdateContext::GetNumAnimOps during its update to compute the count.
	 *
	 * The traversal counts the poses of every AnimOp in its list, the jumped AnimOps too. A node that uses a skip
	 * must thus account for the jumped range in its ValidateAnimOps override, when the AnimOps that run in its place
	 * do not have the same net effect. In a checked build, UpdateGraph also counts the poses of the AnimOps that run,
	 * with ForEachExecutedAnimOp, and reports a list that does not leave exactly one pose.
	 *
	 * Only a top-level list can hold it, because the count is a number of top-level entries. An array view that
	 * holds one asserts in a checked build, and a tuple that holds one does not compile.
	 *
	 * The struct is final: the evaluation loops cast every AnimOp that has the skip bit to this type.
	 */
	USTRUCT()
	struct FUAFSkipAnimOp final : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFSkipAnimOp)

		// Read by TUAFAnimOpTuple, which rejects this type without a dependency on this header
		static constexpr bool bIsTopLevelOnlyAnimOp = true;

		UE_API FUAFSkipAnimOp();

		// Returns how many of the AnimOps that follow this one the evaluation jumps over
		[[nodiscard]] int32 GetNumAnimOpsToSkip() const;

		// Sets how many of the AnimOps that follow this one the evaluation jumps over
		void SetNumAnimOpsToSkip(int32 InNumAnimOpsToSkip);

	private:
		UPROPERTY(VisibleAnywhere, Category = Properties)
		int32 NumAnimOpsToSkip = 0;
	};

	// Calls Functor(FUAFAnimOp&) for every top-level AnimOp that an evaluation of the list runs, in order
	// It jumps over the AnimOps that a skip covers, and does not call Functor for the skip AnimOps themselves,
	// since they do nothing
	// Every loop that runs or inspects the AnimOps of an update must use this, so that all of them agree
	template<typename FunctorType>
	void ForEachExecutedAnimOp(TConstArrayView<FUAFAnimOp*> AnimOps, FunctorType&& Functor);

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline int32 FUAFSkipAnimOp::GetNumAnimOpsToSkip() const
	{
		return NumAnimOpsToSkip;
	}

	inline void FUAFSkipAnimOp::SetNumAnimOpsToSkip(int32 InNumAnimOpsToSkip)
	{
		checkf(InNumAnimOpsToSkip >= 0, TEXT("A skip AnimOp can only jump forward."));
		NumAnimOpsToSkip = InNumAnimOpsToSkip;
	}

	template<typename FunctorType>
	inline void ForEachExecutedAnimOp(TConstArrayView<FUAFAnimOp*> AnimOps, FunctorType&& Functor)
	{
		const int32 NumAnimOps = AnimOps.Num();
		for (int32 AnimOpIndex = 0; AnimOpIndex < NumAnimOps; )
		{
			FUAFAnimOp& AnimOp = *AnimOps[AnimOpIndex];

			// One test of the skip bit on the common path: a skip jumps, any other AnimOp runs
			if (AnimOp.IsSkipAnimOp()) [[unlikely]]
			{
				// The clamp keeps a corrupt count from overflowing the index or jumping backward. A jump past the end
				// ends the walk
				const int32 NumAnimOpsToSkip = static_cast<const FUAFSkipAnimOp&>(AnimOp).GetNumAnimOpsToSkip();
				AnimOpIndex += 1 + FMath::Clamp(NumAnimOpsToSkip, 0, NumAnimOps - AnimOpIndex - 1);
				continue;
			}

			Functor(AnimOp);
			++AnimOpIndex;
		}
	}
}

#undef UE_API
