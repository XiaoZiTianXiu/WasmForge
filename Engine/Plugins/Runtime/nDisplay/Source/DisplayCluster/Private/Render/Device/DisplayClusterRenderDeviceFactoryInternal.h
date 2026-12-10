// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/Device/IDisplayClusterRenderDeviceFactory.h"


/**
 * Factory for internal rendering devices
 */
class FDisplayClusterRenderDeviceFactoryInternal
	: public IDisplayClusterRenderDeviceFactory
{
public:
	FDisplayClusterRenderDeviceFactoryInternal() = default;
	virtual ~FDisplayClusterRenderDeviceFactoryInternal() = default;

public:
	virtual TSharedPtr<IDisplayClusterRenderDevice, ESPMode::ThreadSafe> Create(const FString& InDeviceType) override;
};
