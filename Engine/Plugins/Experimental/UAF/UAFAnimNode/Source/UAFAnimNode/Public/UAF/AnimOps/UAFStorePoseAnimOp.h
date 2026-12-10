// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFStorePoseAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Pops a pose off the stack and stores it in the provided FPoseValueBundleSnapshot.
	USTRUCT()
	struct FUAFStorePoseAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFStorePoseAnimOp)

		UE_API FUAFStorePoseAnimOp();
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		// Sets the pose snapshot to store the popped pose in
		UE_API void SetPoseSnapshot(FPoseValueBundleSnapshot* InPoseSnapshot);

	private:

		// The pose snapshot to store into. Not owned, must outlive this AnimOp
		FPoseValueBundleSnapshot* PoseSnapshot = nullptr;
	};
}

#undef UE_API
