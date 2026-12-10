// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOpCore/UAFCachedPoseKey.h"

#include "UAFPushCachedPoseAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Reads a cached pose by key and pushes a non-owning immutable reference to it onto the eval stack.
	// The pose must have been cached earlier in the same eval pass with the same key.
	// Downstream ops that need to mutate the pushed entry will copy lazily via GetMutable().
	// If no pose with the given key exists, pushes an empty bundle as a fallback and warns once until the pose is cached again.
	USTRUCT()
	struct FUAFPushCachedPoseAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFPushCachedPoseAnimOp)

		UE_API FUAFPushCachedPoseAnimOp();
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		UE_API void SetCachedPoseKey(const FUAFCachedPoseKey& InKey);

	private:
		// Key of the cached pose to read back. Must match the key used when caching.
		FUAFCachedPoseKey CachedPoseKey;

		// Set after warning about a missing cached pose, so a pose that stays missing logs once and not every evaluation
		bool bHasWarnedMissingCachedPose = false;
	};
}

#undef UE_API
