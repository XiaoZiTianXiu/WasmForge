// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/CreateControlAssetRigSettings.h"
#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CreateControlAssetRigSettings)


UCreateControlPoseAssetRigSettings::UCreateControlPoseAssetRigSettings(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	AssetName = FString("ControlRigPose");
}

