// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DownlinkBandwidthManagerConfig.h"
#include "DownlinkBandwidthManager.h"
#include "HAL/IConsoleManager.h"


void UDownlinkBandwidthManagerConfig::PostReloadConfig(class FProperty* PropertyThatWasLoaded)
{
	SetConfigurableValues();
}

void UDownlinkBandwidthManagerConfig::SetConfigurableValues()
{
	FDownlinkBandwidthManager& Manager = FDownlinkBandwidthManager::Get();

	Manager.SetGameplayBandwidthCapMinimum(MinimumGameplayReservedBandwidthInKbps);
}
