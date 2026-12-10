// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFCopyPoseToVariableAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

struct FUAFValueBundle;

namespace UE::UAF
{
	// Copies the pose on top of the evaluation stack into a pose value bundle, leaving the stack unchanged.
	USTRUCT()
	struct FUAFCopyPoseToVariableAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFCopyPoseToVariableAnimOp)

		UE_API FUAFCopyPoseToVariableAnimOp();
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		// Sets the value bundle the peeked pose is copied into, nullptr copies nothing
		UE_API void SetOutputPose(FUAFValueBundle* InOutputPose);

	private:
		// The value bundle to copy into. Not owned, resolved every update by the owning node
		FUAFValueBundle* OutputPose = nullptr;
	};
}

#undef UE_API
