// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetTools/CameraAssetEditor.h"

#include "Core/CameraAsset.h"
#include "EditorModeManager.h"
#include "Toolkits/CameraAssetEditorToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraAssetEditor)

void UCameraAssetEditor::Initialize(TObjectPtr<UCameraAsset> InCameraAsset)
{
	CameraAsset = InCameraAsset;

	Super::Initialize();
}

void UCameraAssetEditor::GetObjectsToEdit(TArray<UObject*>& InObjectsToEdit)
{
	InObjectsToEdit.Add(CameraAsset.Get());
}

TSharedPtr<FBaseAssetToolkit> UCameraAssetEditor::CreateToolkit()
{
	return MakeShared<UE::Cameras::FCameraAssetEditorToolkit>(this);
}

