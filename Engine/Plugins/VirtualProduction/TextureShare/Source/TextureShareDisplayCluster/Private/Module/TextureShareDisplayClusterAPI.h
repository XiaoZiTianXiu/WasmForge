// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ITextureShareDisplayClusterAPI.h"

/**
 * Private API for nDisplay integration with TextureShare implementation
 */
class FTextureShareDisplayClusterAPI
	: public ITextureShareDisplayClusterAPI
{
public:
	FTextureShareDisplayClusterAPI();
	virtual ~FTextureShareDisplayClusterAPI();

public:
	virtual bool TextureSharePolicySetProjectionData(const TSharedPtr<class IDisplayClusterProjectionPolicy, ESPMode::ThreadSafe>& InPolicy, const TArray<FTextureShareCoreManualProjection>& InProjectionData) override;

public:
	bool StartupModule();
	void ShutdownModule();

private:
	// Available projection policies factories
	TMap<FString, TSharedPtr<class IDisplayClusterProjectionPolicyFactory>> ProjectionPolicyFactories;

	// Available postprocess factories
	TMap<FString, TSharedPtr<class IDisplayClusterPostProcessFactory>> PostprocessAssets;

	bool bModuleActive = false;
};
