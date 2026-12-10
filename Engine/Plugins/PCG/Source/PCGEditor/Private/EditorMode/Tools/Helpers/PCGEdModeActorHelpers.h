// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Helpers/PCGActorHelpers.h"

namespace UE::PCG::EditorMode
{
	namespace Tags
	{
		const FLazyName ToolGeneratedTag = "PCG Tool";
	}

	namespace Actor
	{
		/** Level that tool actors are spawned in: the world's current level, or its persistent level if there is none. */
		ULevel* GetSpawnLevel(UWorld* World);
		/** Spawn an actor for the toolkit with spawn parameters. */
		AActor* Spawn(const UPCGActorHelpers::FSpawnDefaultActorParams& SpawnParams);
		/** Spawn an actor for the toolkit with explicit parameters. */
		AActor* Spawn(UWorld* World, FName ActorName, const FTransform& Transform = FTransform::Identity);
		/** Helper to spawn a temporary working actor for a tool. */
		AActor* SpawnWorking(UWorld* World, const FTransform& Transform = FTransform::Identity, TSubclassOf<AActor> ActorClass = AActor::StaticClass());
	}

	namespace PCGComponent
	{
		/** Find a PCG Component on an actor if it exists. */
		UPCGComponent* Find(const AActor* Owner, const FName ToolTag);
		/** Spawn a PCG Component on an actor. */
		UPCGComponent* Create(AActor* Owner, FName ComponentName);
		/** Helper to spawn a temporary working PCG component for a tool. */
		UPCGComponent* CreateWorking(AActor* Owner);
	}
}
