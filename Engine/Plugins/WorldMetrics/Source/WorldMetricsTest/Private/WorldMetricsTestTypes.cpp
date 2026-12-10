// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldMetricsTestTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WorldMetricsTestTypes)

//---------------------------------------------------------------------------------------------------------------------
// UMockWorldMetricBase
//---------------------------------------------------------------------------------------------------------------------

void UMockWorldMetricBase::Initialize()
{
	++InitializeCount;
}

void UMockWorldMetricBase::Deinitialize()
{
	++DeinitializeCount;
}

void UMockWorldMetricBase::Update(float /*DeltaTimeInSeconds*/)
{
	++UpdateCount;
}

//---------------------------------------------------------------------------------------------------------------------
// UMockWorldMetricsExtensionBase
//---------------------------------------------------------------------------------------------------------------------

UMockWorldMetricsExtensionBase::FInitializeDeinitializeDelegate UMockWorldMetricsExtensionBase::OnInitializeDeinitialize;

void UMockWorldMetricsExtensionBase::Initialize()
{
	++InitializeCount;
	OnInitializeDeinitialize.ExecuteIfBound(this, true);
}

void UMockWorldMetricsExtensionBase::Deinitialize()
{
	++DeinitializeCount;
	OnInitializeDeinitialize.ExecuteIfBound(this, false);
}

void UMockWorldMetricsExtensionBase::OnAcquire(UObject* InOwner)
{
	++OnAcquireCount;
}

void UMockWorldMetricsExtensionBase::OnRelease(UObject* InOwner)
{
	++OnReleaseCount;
}
