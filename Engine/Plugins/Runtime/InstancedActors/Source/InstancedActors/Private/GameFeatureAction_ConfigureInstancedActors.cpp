// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFeatureAction_ConfigureInstancedActors.h"
#include "InstancedActorsSettings.h"
#include "InstancedActorsSubsystem.h"
#include "GameFeaturesSubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameFeatureAction_ConfigureInstancedActors)


void UGameFeatureAction_ConfigureInstancedActors::OnGameFeatureActivating(FGameFeatureActivatingContext& Context)
{
	Super::OnGameFeatureActivating(Context);

	GetMutableDefault<UInstancedActorsProjectSettings>()->RegisterConfigOverride(*this, ConfigOverride);
}

void UGameFeatureAction_ConfigureInstancedActors::OnGameFeatureDeactivating(FGameFeatureDeactivatingContext& Context)
{
	GetMutableDefault<UInstancedActorsProjectSettings>()->UnregisterConfigOverride(*this);

	Super::OnGameFeatureDeactivating(Context);
}
