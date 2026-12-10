// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFDuplicatePoseAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// An AnimOp that pushes a copy of the top entry of the evaluation stack, leaving the
	// original in place. The new entry is an independent owning copy of the pose data, so
	// it remains valid regardless of what later happens to the original.
	USTRUCT()
	struct FUAFDuplicatePoseAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFDuplicatePoseAnimOp)

		UE_API FUAFDuplicatePoseAnimOp();
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;
	};
}

#undef UE_API
