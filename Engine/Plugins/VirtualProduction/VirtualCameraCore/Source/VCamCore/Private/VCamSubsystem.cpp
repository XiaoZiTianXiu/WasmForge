// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VCamSubsystem.h"

#include "VCamComponent.h"

UVCamComponent* UVCamSubsystem::GetVCamComponent() const
{
	return GetTypedOuter<UVCamComponent>();
}
