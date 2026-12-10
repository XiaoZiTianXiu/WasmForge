// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/Core/Analytics/NetAnalyticsAggregatorConfig.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NetAnalyticsAggregatorConfig)


/**
 * UNetAnalyticsAggregatorConfig
 */
UNetAnalyticsAggregatorConfig::UNetAnalyticsAggregatorConfig(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UNetAnalyticsAggregatorConfig::OverridePerObjectConfigSection(FString& SectionName)
{
	SectionName = GetName() + TEXT(" ") + GetClass()->GetName();
}

