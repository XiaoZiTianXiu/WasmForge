// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFLoadPoseAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Push a pose onto the stack from the provided FPoseValueBundleSnapshot.
	// If the snapshot was captured against a schema other than the one currently being evaluated with it is treated as empty.
	USTRUCT()
	struct FUAFLoadPoseAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFLoadPoseAnimOp)

		UE_API FUAFLoadPoseAnimOp();
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		// Sets the pose snapshot to load the pose from
		UE_API void SetPoseSnapshot(const FPoseValueBundleSnapshot* InPoseSnapshot);

	private:

		// The pose snapshot to push onto the stack. Not owned, must outlive this AnimOp
		const FPoseValueBundleSnapshot* PoseSnapshot = nullptr;
	};
}

#undef UE_API
