// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFPopPoseAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// An AnimOp that pops the top entry off the evaluation stack and discards it.
	USTRUCT()
	struct FUAFPopPoseAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFPopPoseAnimOp)

		UE_API FUAFPopPoseAnimOp();
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;
	};
}

#undef UE_API
