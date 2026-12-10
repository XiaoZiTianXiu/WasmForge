// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RemoteControlInterceptionProcessor.h"

/**
 * Interceptor implementation that forwards data directly to the processor.
 */
class FRemoteControlInterceptionForwardInterceptor : public IRemoteControlInterceptionFeatureInterceptor
{
public:
	FRemoteControlInterceptionForwardInterceptor() = default;
	virtual ~FRemoteControlInterceptionForwardInterceptor() override = default;

protected:
	//~ Begin IRemoteControlInterceptionCommands
	virtual ERCIResponse SetObjectProperties(FRCIPropertiesMetadata& InObjectProperties) override;
	virtual ERCIResponse ResetObjectProperties(FRCIObjectMetadata& InObject) override;
	virtual ERCIResponse InvokeCall(FRCIFunctionMetadata& InFunction) override;
	virtual ERCIResponse SetPresetController(FRCIControllerMetadata& InController) override;
	//~ End IRemoteControlInterceptionCommands
};