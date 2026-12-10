// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PVDistributionBaseSettings.h"
#include "PVCommon.h"

#if WITH_EDITOR
FLinearColor UPVDistributionBaseSettings::GetNodeTitleColor() const
{
	return PV::NodeColors::Foliage;
}

FText UPVDistributionBaseSettings::GetCategoryOverride() const
{
	return PV::Categories::DistributionSettings;
}

#endif
