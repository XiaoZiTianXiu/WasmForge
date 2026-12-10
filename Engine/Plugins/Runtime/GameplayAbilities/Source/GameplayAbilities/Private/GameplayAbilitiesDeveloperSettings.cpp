// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayAbilitiesDeveloperSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameplayAbilitiesDeveloperSettings)

#if WITH_EDITOR
bool UGameplayAbilitiesDeveloperSettings::CanEditChange(const FProperty* InProperty) const
{
	bool bCanEdit = Super::CanEditChange(InProperty);
	if (InProperty->GetName() == GET_MEMBER_NAME_CHECKED(ThisClass, GlobalGameplayCueManagerClass))
	{
		bCanEdit = GlobalGameplayCueManagerName.IsNull();
	}
	if (InProperty->GetName() == GET_MEMBER_NAME_CHECKED(ThisClass, DefaultGameplayModEvaluationChannel))
	{
		bCanEdit = bAllowGameplayModEvaluationChannels;
	}
	if (InProperty->GetName() == GET_MEMBER_NAME_CHECKED(ThisClass, GameplayModEvaluationChannelAliases))
	{
		bCanEdit = bAllowGameplayModEvaluationChannels;
	}
	return bCanEdit;
}
#endif
