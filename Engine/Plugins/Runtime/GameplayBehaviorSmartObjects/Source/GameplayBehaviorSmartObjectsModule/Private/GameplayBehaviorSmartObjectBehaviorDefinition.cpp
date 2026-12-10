// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayBehaviorSmartObjectBehaviorDefinition.h"
#include "GameplayBehaviorConfig.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameplayBehaviorSmartObjectBehaviorDefinition)

#if WITH_EDITOR
void UGameplayBehaviorSmartObjectBehaviorDefinition::GetPreloadDependencies(TArray<UObject*>& OutDeps)
{
	Super::GetPreloadDependencies(OutDeps);

	if (GameplayBehaviorConfig)
	{
		OutDeps.Add(GameplayBehaviorConfig);
	}
}
#endif //WITH_EDITOR
