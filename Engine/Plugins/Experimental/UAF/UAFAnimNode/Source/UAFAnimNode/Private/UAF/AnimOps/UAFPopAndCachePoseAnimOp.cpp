// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFPopAndCachePoseAnimOp.h"

#include "Logging/StructuredLog.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

namespace UE::UAF
{
	FUAFPopAndCachePoseAnimOp::FUAFPopAndCachePoseAnimOp()
	: FUAFAnimOp(1,0)
	{
		InitializeAs<FUAFPopAndCachePoseAnimOp>();
	}

	void FUAFPopAndCachePoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "CachedPoseKey", CachedPoseKey.GetDebugName());

		// Always pop to keep the stack accounting consistent with the (1,0) input/output.
		// If no valid key is set the source is discarded, otherwise ownership moves into the cache map.
		FPoseValueBundleCoWRef Input = Evaluator.GetEvaluationStack().Pop();
		if (CachedPoseKey.IsValid())
		{
			Evaluator.CachePose(CachedPoseKey, MoveTemp(Input));
		}
		else
		{
			UE_CLOGFMT(!bHasWarnedInvalidKey, LogAnimation, Error,
				"Tried to cache a pose with an invalid key, the pose will be popped but not cached. [Host: {HostName}]",
				GetPathNameSafe(Evaluator.GetHostObject()));
			bHasWarnedInvalidKey = true;
		}
	}

	void FUAFPopAndCachePoseAnimOp::SetCachedPoseKey(const FUAFCachedPoseKey& InKey)
	{
		CachedPoseKey = InKey;
		bHasWarnedInvalidKey = false;
	}
}
