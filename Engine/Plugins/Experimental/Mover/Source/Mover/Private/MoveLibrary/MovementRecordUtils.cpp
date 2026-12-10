// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoveLibrary/MovementRecordUtils.h"
#include "MoveLibrary/MovementRecord.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovementRecordUtils)

void UMovementRecordUtils::K2_SetDeltaSeconds(FMovementRecord& OutMovementRecord, float DeltaSeconds)
{
	OutMovementRecord.SetDeltaSeconds(DeltaSeconds);
}

const FVector& UMovementRecordUtils::K2_GetTotalMoveDelta(const FMovementRecord& MovementRecord)
{
	return MovementRecord.GetTotalMoveDelta();
}

const FVector& UMovementRecordUtils::K2_GetRelevantMoveDelta(const FMovementRecord& MovementRecord)
{
	return MovementRecord.GetRelevantMoveDelta();
}

FVector UMovementRecordUtils::K2_GetRelevantVelocity(const FMovementRecord& MovementRecord)
{
	return MovementRecord.GetRelevantVelocity();
}	
