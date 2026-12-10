// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataStorage/Features.h"

namespace UE::Editor::DataStorage
{
	const FName StorageFeatureName = "EditorDataStorage";
	const FName CompatibilityFeatureName = "EditorDataStorageCompatibility";
	const FName UiFeatureName = "EditorDataStorageUi";
	
	FSimpleMulticastDelegate& OnEditorDataStorageFeaturesEnabled()
	{
		static FSimpleMulticastDelegate OnTedsFeaturesEnabled;
		return OnTedsFeaturesEnabled;
	}

	bool AreEditorDataStorageFeaturesEnabled()
	{
		return IModularFeatures::Get().IsModularFeatureAvailable(StorageFeatureName)
			&& IModularFeatures::Get().IsModularFeatureAvailable(CompatibilityFeatureName)
			&& IModularFeatures::Get().IsModularFeatureAvailable(UiFeatureName);
	}
} // namespace UE::Editor::DataStorage
