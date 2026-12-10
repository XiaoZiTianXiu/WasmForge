// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR
#include "WorldPartition/ErrorHandling/WorldPartitionStreamingGenerationErrorHandler.h"
#include "WorldPartition/WorldPartitionActorDescInstanceViewInterface.h"

FString IStreamingGenerationErrorHandler::GetActorName(const IWorldPartitionActorDescInstanceView& ActorDescView)
{
	const FString ActorPath = ActorDescView.GetActorSoftPath().GetLongPackageName();
	const FString ActorLabel = ActorDescView.GetActorLabelOrName().ToString();
	return ActorPath + TEXT(".") + ActorLabel;
}

FString IStreamingGenerationErrorHandler::GetFullActorName(const IWorldPartitionActorDescInstanceView& ActorDescView)
{
	const FString ActorPackage = ActorDescView.GetActorPackage().ToString();
	return GetActorName(ActorDescView) + TEXT(" (") + ActorPackage + TEXT(")");
}
#endif
