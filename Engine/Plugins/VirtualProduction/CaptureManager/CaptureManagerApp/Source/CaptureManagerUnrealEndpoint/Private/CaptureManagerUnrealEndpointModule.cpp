// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerUnrealEndpointModule.h"

void FCaptureManagerUnrealEndpointModule::StartupModule()
{
	EndpointManager = MakeShared<UE::CaptureManager::FUnrealEndpointManager>();
}

void FCaptureManagerUnrealEndpointModule::ShutdownModule()
{
	EndpointManager.Reset();
}

TSharedRef<UE::CaptureManager::FUnrealEndpointManager> FCaptureManagerUnrealEndpointModule::GetEndpointManager() const
{
	return EndpointManager.ToSharedRef();
}

TOptional<TSharedRef<UE::CaptureManager::FUnrealEndpointManager>> FCaptureManagerUnrealEndpointModule::GetEndpointManagerIfValid() const
{
	if (EndpointManager.IsValid())
	{
		return EndpointManager.ToSharedRef();
	}

	return {};
}

IMPLEMENT_MODULE(FCaptureManagerUnrealEndpointModule, CaptureManagerUnrealEndpoint);