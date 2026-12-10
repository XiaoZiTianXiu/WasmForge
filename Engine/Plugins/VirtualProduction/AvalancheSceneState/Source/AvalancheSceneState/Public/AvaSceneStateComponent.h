// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneStateComponent.h"
#include "AvaSceneStateComponent.generated.h"

UCLASS(HideCategories=(Activation, AssetUserData, Cooking, Input, Navigation, Tags))
class UAvaSceneStateComponent : public USceneStateComponent
{
	GENERATED_BODY()

	UAvaSceneStateComponent(const FObjectInitializer& InObjectInitializer);
};
