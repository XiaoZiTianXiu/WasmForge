// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFInertializePoseAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFInertializePoseAnimOp
	 *
	 * An AnimOp that takes as input four poses - two snapshots from the source and two snapshots from 
	 * the target - and pushes onto the stack an additive that takes the Target towards the Source that 
	 * decays according to the provided Duration and TimeElapsed.
	 * 
	 * It expects the pose stack to be as follows:
	 * 
	 *	Top 0: CurrTarget
	 *	    1: PrevTarget
	 *	    2: CurrSource
	 *	    3: PrevSource
	 * 
	 */
	USTRUCT()
	struct FUAFInertializePoseAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFInertializePoseAnimOp)

		UE_API FUAFInertializePoseAnimOp();

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		// Set the DeltaTime to use for the source pose velocity computation
		UE_API void SetPoseDeltaTime(float InPoseDeltaTime);

		// Set the inertialization duration
		UE_API void SetDuration(float InDuration);

		// Set time elapsed 
		UE_API void SetTimeElapsed(float InTimeElapsed);

	protected:

		// Delta Time between the pose snapshots for source and target
		float PoseDeltaTime = 0.0f;

		// Duration of the inertialization
		float Duration = 0.0f;

		// Time elapsed in the inertialization
		float TimeElapsed = 0.0f;
	};
}

#undef UE_API
