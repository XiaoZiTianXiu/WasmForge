// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/ReplicationSystem/Prioritization/NetObjectCountLimiter.h"
#include "TestNetObjectCountLimiter.generated.h"

// Config for NetObjectCuuntLimiter in Fill mode.
UCLASS()
class UNetObjectCountLimiterFillTestConfig : public UNetObjectCountLimiterConfig
{
	GENERATED_BODY()

public:
	UNetObjectCountLimiterFillTestConfig();
};
