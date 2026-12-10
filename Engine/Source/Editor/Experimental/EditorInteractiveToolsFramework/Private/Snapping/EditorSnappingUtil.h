// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"
#include "ToolContextInterfaces.h"

namespace UE::EditorSnappingUtil
{
	/**
	 * Utility function to get all components of the given type from one or more Actors.
	 * @return true if any components found.
	 */
	template <typename ComponentType UE_REQUIRES(std::is_base_of_v<UActorComponent, std::decay_t<ComponentType>>)>
	bool GetActorComponents(const TConstArrayView<AActor*>& InActors, TArray<const ComponentType*>& OutComponents)
	{
		OutComponents.Reset();
		OutComponents.Reserve(InActors.Num());

		for (const AActor* Actor : InActors)
		{
			if (!Actor)
			{
				continue;
			}

			TArray<const ComponentType*> ComponentsInActor;
			Actor->GetComponents<const ComponentType>(ComponentsInActor, true);

			OutComponents.Append(ComponentsInActor);
		}

		return !OutComponents.IsEmpty();
	}
}
