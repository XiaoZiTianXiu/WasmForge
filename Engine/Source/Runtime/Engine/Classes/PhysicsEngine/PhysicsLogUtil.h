// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"

class AActor;

class FString;
class UActorComponent;

namespace PhysicsLogUtil
{
	ENGINE_API FString MakeComponentNetIDString(const UActorComponent* Component);
	ENGINE_API FString MakeComponentNameString(const UActorComponent* Component);
	ENGINE_API FString MakeActorNameString(const UActorComponent* ActorComponent);
	ENGINE_API FString MakeActorNameString(const AActor* Actor);
}
