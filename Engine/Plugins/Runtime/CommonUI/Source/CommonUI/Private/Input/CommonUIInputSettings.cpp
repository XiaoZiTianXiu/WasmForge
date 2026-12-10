// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/CommonUIInputSettings.h"
#include "GameplayTagContainer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CommonUIInputSettings)

const UCommonUIInputSettings& UCommonUIInputSettings::Get()
{
	return *GetDefault<UCommonUIInputSettings>();
}

void UCommonUIInputSettings::PostInitProperties()
{
	Super::PostInitProperties();
}

const FUIInputAction* UCommonUIInputSettings::FindAction(FUIActionTag ActionTag) const
{
	return InputActions.FindByPredicate([ActionTag](const FUIInputAction& Action) { return Action.ActionTag == ActionTag; });
}

