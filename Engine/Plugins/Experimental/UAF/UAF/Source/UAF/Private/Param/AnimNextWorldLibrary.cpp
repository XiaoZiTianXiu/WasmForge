// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextWorldLibrary.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextWorldLibrary)

double UAnimNextWorldLibrary::GetTimeSeconds(UWorld* InWorld)
{
	return InWorld->GetTimeSeconds();
}

double UAnimNextWorldLibrary::GetUnpausedTimeSeconds(UWorld* InWorld)
{
	return InWorld->GetUnpausedTimeSeconds();
}

double UAnimNextWorldLibrary::GetRealTimeSeconds(UWorld* InWorld)
{
	return InWorld->GetRealTimeSeconds();
}

float UAnimNextWorldLibrary::GetDeltaSeconds(UWorld* InWorld)
{
	return InWorld->GetDeltaSeconds();
}
