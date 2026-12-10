// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PoseSearch/PoseSearchHistory.h"
#include "EvaluationVM/EvaluationVM.h"

namespace UE::PoseSearch
{
	extern UAFPOSESEARCH_API const UE::UAF::FEvaluationVMStackName POSEHISTORY_STACK_NAME;

	struct FPoseHistoryEvaluationHelper
	{
		TSharedPtr<UE::PoseSearch::FGenerateTrajectoryPoseHistory, ESPMode::ThreadSafe> PoseHistoryPtr = nullptr;
	};
}

namespace UE::UAF
{
	ANIM_NEXT_ENABLE_EVALUATION_STACK_USAGE(TUniquePtr<UE::PoseSearch::FPoseHistoryEvaluationHelper>);
}