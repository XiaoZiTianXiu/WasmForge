// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/Util/TestUtil.h"

#include "Engine/World.h"

AActor* UE::LevelSnapshots::Private::Tests::Spawn(UWorld* World, FName Name, UClass* Class)
{
	FActorSpawnParameters Params;
	Params.Name = Name;
	Params.bNoFail = true;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor(Class, {}, {}, Params);
}
