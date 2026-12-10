// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"

#include "DownlinkBandwidthManagerConfig.generated.h"

#define UE_API DOWNLINKBANDWIDTHMANAGER_API


UCLASS(config = Engine, MinimalAPI)
class UDownlinkBandwidthManagerConfig : public UObject
{
	GENERATED_BODY()
public:
	UDownlinkBandwidthManagerConfig() {};

	UE_API virtual void PostReloadConfig(class FProperty* PropertyThatWasLoaded) override;

	void SetConfigurableValues();

	// The per platform configurable amount to act as the smallest amount of bandwidth 
	// to use for preserving gameplay traffic bandwidth availability.
	UPROPERTY(Config)
	int32 MinimumGameplayReservedBandwidthInKbps = 500;
};
#undef UE_API