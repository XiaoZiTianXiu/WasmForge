// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ITextureShareDisplayCluster.h"
#include "Module/TextureShareDisplayClusterAPI.h"

/**
 * Module Impl
 */
class FTextureShareDisplayCluster
	: public ITextureShareDisplayCluster
{
public:
	FTextureShareDisplayCluster();
	virtual ~FTextureShareDisplayCluster();

public:
	// IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	// ~IModuleInterface

	virtual ITextureShareDisplayClusterAPI& GetTextureShareDisplayClusterAPI() override;

protected:
	TUniquePtr<FTextureShareDisplayClusterAPI> TextureShareDisplayClusterAPI;
};
