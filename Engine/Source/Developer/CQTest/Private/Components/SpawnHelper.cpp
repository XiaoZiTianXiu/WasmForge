// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/SpawnHelper.h"

FSpawnHelper::~FSpawnHelper() 
{
	if (GameWorld)
	{
		GameWorld->RemoveFromRoot();
		GameWorld = nullptr;
	}
}

UWorld& FSpawnHelper::GetWorld()
{
	if (!GameWorld)
	{
		GameWorld = CreateWorld();
		check(GameWorld);
		GameWorld->AddToRoot();
	}

	return *GameWorld;
}