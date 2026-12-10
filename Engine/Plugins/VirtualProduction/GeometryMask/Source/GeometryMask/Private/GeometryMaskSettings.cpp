// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryMaskSettings.h"

float UGeometryMaskSettings::GetDefaultResolutionMultiplier() const
{
	return FMath::Clamp(DefaultResolutionMultiplier, 0.25, 16.0);
}

void UGeometryMaskSettings::SetDefaultResolutionMultiplier(const float InValue)
{
	DefaultResolutionMultiplier = InValue;
}
