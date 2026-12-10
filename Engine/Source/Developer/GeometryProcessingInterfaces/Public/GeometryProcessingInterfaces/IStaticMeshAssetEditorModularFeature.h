// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Features/IModularFeature.h"

/**
 * This interface acts as a connector to the (optional) Static Mesh Asset Editor plugin. If the plugin is available,
 * then it can be retrieved via IModularFeatures::Get().GetModularFeatureImplementation or related methods.
 */
class IStaticMeshAssetEditorModularFeature : public IModularFeature
{
public:
	virtual ~IStaticMeshAssetEditorModularFeature() {}

	virtual void LaunchStaticMeshAssetEditor(const TArray<TObjectPtr<UObject>>& Objects)
	{
		check(false);		// not implemented in base class
	}

	virtual bool CanLaunchStaticMeshAssetEditor(const TArray<TObjectPtr<UObject>>& Objects)
	{
		check(false);		// not implemented in base class
		return false;
	}

	// Modular feature name to register for retrieval during runtime
	static const FName GetModularFeatureName()
	{
		return TEXT("StaticMeshAssetEditorModularFeature");
	}
};
