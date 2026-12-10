// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Templates/SubclassOf.h"
#include "Engine/DeveloperSettings.h"
#include "AnimationModifier.h"
#include "AnimationModifierSettings.generated.h"

UCLASS(config=Engine, meta=(DisplayName="Animation Modifiers"))
class UAnimationModifierSettings : public UDeveloperSettings
{
public:
	GENERATED_BODY()
	
	/** Set of Animation Modifiers to be added whenever a new Animation Sequence is imported */
	UPROPERTY(config, EditAnywhere, Category = Modifiers)
	TArray<TSubclassOf<UAnimationModifier>> DefaultAnimationModifiers;

	/** Whether or not to apply animation modifiers post (re)import */
	UPROPERTY(config, EditAnywhere, Category = Modifiers)
	bool bApplyAnimationModifiersOnImport = false;
};