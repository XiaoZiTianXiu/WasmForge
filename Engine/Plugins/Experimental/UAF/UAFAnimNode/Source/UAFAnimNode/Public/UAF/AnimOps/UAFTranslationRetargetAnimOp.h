// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOps/UAFRetargetMethodDesc.h"
#include "UAF/ValueRuntime/PoseValueBundleRetargetingTools.h"

#include "UAFTranslationRetargetAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFTranslationRetargetAnimOp
	 *
	 * Translation retargets the input pose using the per-bone retarget modes baked
	 * into the active named set. Passes the pose through unchanged when the source skeleton's
	 * bind pose is not available.
	 */
	USTRUCT()
	struct FUAFTranslationRetargetAnimOp : public FUAFRetargetAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFTranslationRetargetAnimOp)

		UE_API FUAFTranslationRetargetAnimOp();

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	private:
		// Cached retargeting pairs, rebuilt only when the source or target changes
		FPoseValueBundleRetargetData RetargetData;

	};

	/**
	 * FUAFTranslationRetargetMethodDesc
	 *
	 * Retargets bone translations using the per-bone retarget modes authored on the skeleton.
	 * The most performant retargeting method, no settings required.
	 */
	USTRUCT(DisplayName = "Translation Retarget")
	struct FUAFTranslationRetargetMethodDesc : public FUAFRetargetMethodDesc
	{
		GENERATED_BODY()

		UE_API virtual TUniquePtr<FUAFRetargetAnimOp> CreateOp() const override;
	};
}

#undef UE_API
