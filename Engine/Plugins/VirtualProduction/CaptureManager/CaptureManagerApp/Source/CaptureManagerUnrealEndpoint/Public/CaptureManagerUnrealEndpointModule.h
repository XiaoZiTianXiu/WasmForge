// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureManagerUnrealEndpointManager.h"

#include "Modules/ModuleManager.h"

class CAPTUREMANAGERUNREALENDPOINT_API FCaptureManagerUnrealEndpointModule 
	: public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	TSharedRef<UE::CaptureManager::FUnrealEndpointManager> GetEndpointManager() const;
	TOptional<TSharedRef<UE::CaptureManager::FUnrealEndpointManager>> GetEndpointManagerIfValid() const;

private:
	TSharedPtr<UE::CaptureManager::FUnrealEndpointManager> EndpointManager;
};

