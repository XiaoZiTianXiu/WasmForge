// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Core/CameraAsset.h"
#include "Toolkits/CameraDirectorAssetEditorMode.h"

namespace UE::Cameras
{

class FSingleCameraDirectorAssetEditorMode
	: public FCameraDirectorAssetEditorMode
	, public ICameraAssetEventHandler
{
public:

	static TSharedPtr<FCameraDirectorAssetEditorMode> CreateInstance(UCameraAsset* InCameraAsset);

	FSingleCameraDirectorAssetEditorMode(UCameraAsset* InCameraAsset);

private:

	TCameraEventHandler<ICameraAssetEventHandler> EventHandler;
};

}  // namespace UE::Cameras

