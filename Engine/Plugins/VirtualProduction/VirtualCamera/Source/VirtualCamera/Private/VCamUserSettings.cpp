// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VCamUserSettings.h"
#include "Misc/Paths.h"

UVirtualCameraUserSettings::UVirtualCameraUserSettings()
{
	PhotoSaveLocation.Path = FPaths::Combine(*FPaths::ProjectSavedDir(), TEXT("VCamPhotos"));
	TextureSaveLocation.Path = TEXT("/Game/VCamPhotos");
	PhotoSaveMode = EVCamPhotoSaveMode::Both;
}