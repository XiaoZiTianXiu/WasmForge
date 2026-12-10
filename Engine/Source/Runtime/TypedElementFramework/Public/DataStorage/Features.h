// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Features/IModularFeatures.h"
#include "UObject/NameTypes.h"
#include "GenericPlatform/GenericPlatform.h"

namespace UE::Editor::DataStorage
{
	TYPEDELEMENTFRAMEWORK_API const extern FName StorageFeatureName;
	TYPEDELEMENTFRAMEWORK_API const extern FName CompatibilityFeatureName;
	TYPEDELEMENTFRAMEWORK_API const extern FName UiFeatureName;

	TYPEDELEMENTFRAMEWORK_API FSimpleMulticastDelegate& OnEditorDataStorageFeaturesEnabled();
	TYPEDELEMENTFRAMEWORK_API bool AreEditorDataStorageFeaturesEnabled();

	template<typename T>
	const T* GetDataStorageFeature(const FName InName)
	{
		if (IModularFeatures::Get().IsModularFeatureAvailable(InName))
		{
			return &IModularFeatures::Get().GetModularFeature<T>(InName);
		}
		return nullptr;
	}

	template<typename T>
	T* GetMutableDataStorageFeature(const FName InName)
	{
		if (IModularFeatures::Get().IsModularFeatureAvailable(InName))
		{
			return &IModularFeatures::Get().GetModularFeature<T>(InName);
		}
		return nullptr;
	}
} // namespace UE::Editor::DataStorage
