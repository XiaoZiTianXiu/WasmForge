// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetTypeActions/AssetTypeActions_TimecodeSynchronizer.h"

#include "AssetEditor/TimecodeSynchronizerEditorToolkit.h"
#include "TimecodeSynchronizer.h"

#define LOCTEXT_NAMESPACE "TimecodeSynchronizerEditor"
PRAGMA_DISABLE_DEPRECATION_WARNINGS
FText FAssetTypeActions_TimecodeSynchronizer::GetName() const
{
	return LOCTEXT("AssetTypeActions_TimecodeSynchronizer", "Timecode Synchronizer");
}

UClass* FAssetTypeActions_TimecodeSynchronizer::GetSupportedClass() const
{
	return UTimecodeSynchronizer::StaticClass();
}

void FAssetTypeActions_TimecodeSynchronizer::OpenAssetEditor(const TArray<UObject*>& InObjects, TSharedPtr<class IToolkitHost> EditWithinLevelEditor)
{
	for (UObject* Obj : InObjects)
	{
		if (UTimecodeSynchronizer* Asset = Cast<UTimecodeSynchronizer>(Obj))
		{
			FTimecodeSynchronizerEditorToolkit::CreateEditor(EToolkitMode::Standalone, EditWithinLevelEditor, Asset);
		}
	}
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS
#undef LOCTEXT_NAMESPACE
