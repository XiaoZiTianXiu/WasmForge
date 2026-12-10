// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/PostProcess/IDisplayClusterPostProcessFactory.h"

/**
 * Postprocess factory for TextureShare over nDisplay
 */
class FTextureSharePostprocessFactory
	: public IDisplayClusterPostProcessFactory
{
public:
	// Constructor for postprocess
	virtual TSharedPtr<IDisplayClusterPostProcess, ESPMode::ThreadSafe> Create(const FString& PostProcessId, const struct FDisplayClusterConfigurationPostprocess* InConfigurationPostProcess) override;

	virtual bool CanBeCreated(const FDisplayClusterConfigurationPostprocess* InConfigurationPostProcess) const;

private:
	// There can only be one TextureShare postprocess per application
	TWeakPtr<IDisplayClusterPostProcess, ESPMode::ThreadSafe> ExistsTextureSharePostprocess;
};
