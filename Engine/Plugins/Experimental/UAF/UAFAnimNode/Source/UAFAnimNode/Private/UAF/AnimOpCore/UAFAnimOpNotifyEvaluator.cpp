// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"

#include "Animation/AnimNotifyQueue.h"

namespace UE::UAF
{
	FUAFAnimOpNotifyEvaluator::FUAFAnimOpNotifyEvaluator(UObject* InHostObject, FUAFNotifyEvaluationResult& InResult)
		: FUAFAnimOpEvaluator(InHostObject)
		, Result(InResult)
	{
	}

	FUAFAnimOpNotifyEvaluator::~FUAFAnimOpNotifyEvaluator() = default;
}
