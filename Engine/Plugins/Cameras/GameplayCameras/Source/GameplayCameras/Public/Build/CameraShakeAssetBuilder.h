// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Build/CameraBuildContext.h"
#include "Core/CameraNodeHierarchy.h"

#define UE_API GAMEPLAYCAMERAS_API

class UCameraShakeAsset;

namespace UE::Cameras
{

class FCameraShakeAssetBuilder
{
public:

	UE_API FCameraShakeAssetBuilder(FCameraBuildContext& InBuildContext);

	UE_API void BuildCameraShake(UCameraShakeAsset* InCameraShake);

private:

	void BuildCameraShakeImpl();

	void UpdateBuildStatus();

private:

	FCameraBuildContext BuildContext;

	UCameraShakeAsset* CameraShake = nullptr;

	FCameraNodeHierarchy CameraNodeHierarchy;
};

}  // namespace UE::Cameras

#undef UE_API
