// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Toolkits/AssetEditorMode.h"

#include "Framework/Docking/LayoutExtender.h"
#include "Framework/MultiBox/MultiBoxExtender.h"

namespace UE::Cameras
{

FAssetEditorMode::FAssetEditorMode()
{
}

FAssetEditorMode::FAssetEditorMode(FName InModeName)
	: ModeName(InModeName)
{
}

FAssetEditorMode::~FAssetEditorMode()
{
}

void FAssetEditorMode::ActivateMode(const FAssetEditorModeActivateParams& InParams)
{
	OnActivateMode(InParams);
}

void FAssetEditorMode::InitToolMenuContext(FToolMenuContext& MenuContext)
{
	OnInitToolMenuContext(MenuContext);
}

void FAssetEditorMode::DeactivateMode(const FAssetEditorModeDeactivateParams& InParams)
{
	OnDeactivateMode(InParams);
}

}  // namespace UE::Cameras

