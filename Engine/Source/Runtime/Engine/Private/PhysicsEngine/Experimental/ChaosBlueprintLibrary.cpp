// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "PhysicsEngine/ChaosBlueprintLibrary.h"
#include "Engine/Engine.h"
#include "Physics/Experimental/ChaosEventRelay.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosBlueprintLibrary)

const UChaosEventRelay* UChaosBlueprintLibrary::GetEventRelayFromContext(UObject* ContextObject)
{
	if (GEngine && ContextObject)
	{
		UWorld* World = GEngine->GetWorldFromContextObject(ContextObject, EGetWorldErrorMode::ReturnNull);
		if (World)
		{
			return World->GetChaosEventRelay();
		}
	}
	return nullptr;
}
