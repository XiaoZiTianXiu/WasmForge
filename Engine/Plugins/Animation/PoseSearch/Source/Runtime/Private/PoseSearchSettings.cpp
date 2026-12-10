// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearch/PoseSearchSettings.h"

UPoseSearchSettings::UPoseSearchSettings()
{
	CategoryName = TEXT("Plugins");
}

const UPoseSearchSettings& UPoseSearchSettings::Get()
{
	UPoseSearchSettings* MutableCDO = GetMutableDefault<UPoseSearchSettings>();
	check(MutableCDO != nullptr)

	return *MutableCDO;
}
