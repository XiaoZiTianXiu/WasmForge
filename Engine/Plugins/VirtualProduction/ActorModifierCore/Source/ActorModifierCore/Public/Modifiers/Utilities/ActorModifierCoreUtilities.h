// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modifiers/ActorModifierCoreBase.h"

namespace UE::ActorModifierCore::Utilities
{
	/** Climbs up the attachment tree to find a modifier with a specific class */
	ACTORMODIFIERCORE_API UActorModifierCoreBase* FindFirstActorModifierByClass(const AActor* InStartActor, const TSubclassOf<UActorModifierCoreBase>& InModifierClass);

	/** Safely gets the actor label or name (if label is empty), returning an empty string if actor is null */
	ACTORMODIFIERCORE_API FString GetActorNameSafe(const AActor* InActor);
}
