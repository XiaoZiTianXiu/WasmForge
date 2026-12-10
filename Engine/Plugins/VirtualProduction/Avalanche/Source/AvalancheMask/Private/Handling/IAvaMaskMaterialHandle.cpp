// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IAvaMaskMaterialHandle.h"

#include "Engine/Engine.h"
#include "Materials/AvaMaskMaterialInstanceSubsystem.h"

UAvaMaskMaterialInstanceSubsystem* UE::AvaMask::Internal::GetMaterialInstanceSubsystem()
{
	return GEngine->GetEngineSubsystem<UAvaMaskMaterialInstanceSubsystem>();
}

bool IAvaMaskMaterialHandle::ApplyModifiedState(const FAvaMask2DSubjectParameters& InModifiedParameters
	, const FStructView& InHandleData
	, TUniqueFunction<void(UMaterialInterface*)>&& InMaterialSetter)
{
	return false;
}

bool IAvaMaskMaterialHandle::ApplyOriginalState(const FStructView& InHandleData
	, TUniqueFunction<void(UMaterialInterface*)>&& InMaterialSetter)
{
	return false;
}
