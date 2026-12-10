// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOpCore/UAFCachedPoseKey.h"

#include "UAFPopAndCachePoseAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Pops the top entry off the evaluation stack and moves it into the cache under the given key.
	// Ownership transfers to the cache on the evaluator, the pose is no longer on the stack after this op runs.
	// Cached entries live for the current eval pass and can be read back by FUAFPushCachedPoseAnimOp.
	USTRUCT()
	struct FUAFPopAndCachePoseAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFPopAndCachePoseAnimOp)

		UE_API FUAFPopAndCachePoseAnimOp();
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		UE_API void SetCachedPoseKey(const FUAFCachedPoseKey& InKey);
	private:
		// Key to store the cached pose under. The same key is used to read it back later in the eval pass.
		FUAFCachedPoseKey CachedPoseKey;

		// Set after logging the invalid key, so a key that stays invalid logs once and not every evaluation
		bool bHasWarnedInvalidKey = false;
	};
}

#undef UE_API
