// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetTools/CameraRigProxyAssetEditor.h"

#include "Core/CameraRigProxyAsset.h"
#include "Toolkits/CameraRigProxyAssetEditorToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraRigProxyAssetEditor)

void UCameraRigProxyAssetEditor::Initialize(TObjectPtr<UCameraRigProxyAsset> InCameraRigProxyAsset)
{
	CameraRigProxyAsset = InCameraRigProxyAsset;

	Super::Initialize();
}

void UCameraRigProxyAssetEditor::GetObjectsToEdit(TArray<UObject*>& InObjectsToEdit)
{
	InObjectsToEdit.Add(CameraRigProxyAsset.Get());
}

TSharedPtr<FBaseAssetToolkit> UCameraRigProxyAssetEditor::CreateToolkit()
{
	using namespace UE::Cameras;
	TSharedPtr<FCameraRigProxyAssetEditorToolkit> Toolkit = MakeShared<FCameraRigProxyAssetEditorToolkit>(this);
	Toolkit->SetCameraRigProxyAsset(CameraRigProxyAsset);
	return Toolkit;
}

