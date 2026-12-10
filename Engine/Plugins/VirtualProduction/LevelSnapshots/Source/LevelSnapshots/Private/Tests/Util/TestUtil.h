// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace UE::LevelSnapshots::Private::Tests
{
	template<typename T>
	static T* Spawn(UWorld* World, FName Name)
	{
		return Cast<T>(Tests::Spawn(World, Name, T::StaticClass()));
	}

	static AActor* Spawn(UWorld* World, FName Name, UClass* Class);
};
