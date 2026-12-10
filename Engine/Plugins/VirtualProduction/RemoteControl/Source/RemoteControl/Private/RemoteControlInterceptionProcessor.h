// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IRemoteControlInterceptionFeature.h"


/**
 * Remote control interception processor feature
 */
class FRemoteControlInterceptionProcessor :
	public IRemoteControlInterceptionFeatureProcessor
{
public:
	FRemoteControlInterceptionProcessor() = default;
	virtual ~FRemoteControlInterceptionProcessor() = default;

public:
	// IRemoteControlInterceptionCommands interface
	virtual void SetObjectProperties(FRCIPropertiesMetadata& InProperties) override;
	virtual void ResetObjectProperties(FRCIObjectMetadata& InObject) override;
	virtual void InvokeCall(FRCIFunctionMetadata& InFunction) override;
	virtual void SetPresetController(FRCIControllerMetadata& InController) override;
	// ~IRemoteControlInterceptionCommands interface
};
