// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Converters/GLTFNameUtilities.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"

FString FGLTFNameUtilities::GetName(const UEnum* Enum, int32 Value)
{
	check(Enum != nullptr);
	const FString DisplayName = Enum->GetDisplayNameTextByValue(Value).ToString();
	return DisplayName.IsEmpty() ? FString::FromInt(Value) : DisplayName;
}

FString FGLTFNameUtilities::GetName(const USceneComponent* Component)
{
	if (const AActor* Owner = Component->GetOwner())
	{
		if (Component == Owner->GetRootComponent())
		{
#if WITH_EDITOR
			return Owner->GetActorLabel();
#else
			return Owner->GetName();
#endif
		}
	}

	return Component->GetName();
}
