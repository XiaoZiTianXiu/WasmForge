// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosClothAsset/ClothEditor.h"
#include "ChaosClothAsset/ClothEditorToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ClothEditor)

DEFINE_LOG_CATEGORY(LogChaosClothAssetEditor);

TSharedPtr<FBaseAssetToolkit> UChaosClothAssetEditor::CreateToolkit()
{
	using namespace UE::Chaos::ClothAsset;
	TSharedPtr<FChaosClothAssetEditorToolkit> Toolkit = MakeShared<FChaosClothAssetEditorToolkit>(this);
	return Toolkit;
}

