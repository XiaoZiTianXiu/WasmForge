// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/Projection/IDisplayClusterProjectionPolicyFactory.h"

/**
 * Projection policy factory for the 'TextureShare' policy
 */
class FTextureShareProjectionPolicyFactory
	: public IDisplayClusterProjectionPolicyFactory
{
public:
	// Constructor for policy
	virtual TSharedPtr<IDisplayClusterProjectionPolicy, ESPMode::ThreadSafe> Create(const FString& ProjectionPolicyId, const struct FDisplayClusterConfigurationProjection* InConfigurationProjectionPolicy) override;
};
