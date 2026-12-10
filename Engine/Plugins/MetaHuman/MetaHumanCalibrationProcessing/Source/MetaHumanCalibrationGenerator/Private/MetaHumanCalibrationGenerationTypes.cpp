// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCalibrationGenerationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanCalibrationGenerationTypes)

bool UMetaHumanCalibrateAsyncResult::SetValue(FMetaHumanCalibrateResult&& InValue)
{
	return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
}

bool UMetaHumanProposeFramesAsyncResult::SetValue(FMetaHumanProposeFramesResult&& InValue)
{
	return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
}

bool UMetaHumanDetectBoardAsyncResult::SetValue(FMetaHumanDetectBoardResult&& InValue)
{
	return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
}
