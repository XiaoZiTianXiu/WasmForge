// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/GameSettingDetailExtension.h"

#include "GameSetting.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameSettingDetailExtension)

void UGameSettingDetailExtension::SetSetting(UGameSetting* InSetting)
{
	NativeSettingAssigned(InSetting);
}

void UGameSettingDetailExtension::NativeSettingAssigned(UGameSetting* InSetting)
{
	if (Setting)
	{
		Setting->OnSettingChangedEvent.RemoveAll(this);
	}

	Setting = InSetting;
	Setting->OnSettingChangedEvent.AddUObject(this, &ThisClass::NativeSettingValueChanged);

	OnSettingAssigned(InSetting);
}

void UGameSettingDetailExtension::NativeSettingValueChanged(UGameSetting* InSetting, EGameSettingChangeReason Reason)
{
	OnSettingValueChanged(InSetting);
}
