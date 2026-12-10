// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SClothEditorAdvancedPreviewDetailsTab.h"
#include "ChaosClothAsset/ClothEditorPreviewScene.h"
#include "IDetailsView.h"

SChaosClothEditorAdvancedPreviewDetailsTab::SChaosClothEditorAdvancedPreviewDetailsTab()
	: SAdvancedPreviewDetailsTab()
{
	PropertyChangedDelegateHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda([this](UObject* Object, struct FPropertyChangedEvent& Event)
	{
		if (Object->IsA<UChaosClothPreviewSceneDescription>())
		{
			SettingsView->InvalidateCachedState();
		}
	});
}

SChaosClothEditorAdvancedPreviewDetailsTab::~SChaosClothEditorAdvancedPreviewDetailsTab()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyChangedDelegateHandle);
}
