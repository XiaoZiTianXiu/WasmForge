// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

#define UE_API BACKCHANNEL_API

class IBackChannelSocketConnection;

/**
 *	Main module and factory interface for Backchannel connections
 */
class IBackChannelTransport : public IModuleInterface
{
public:

	static inline bool IsAvailable(void)
	{
		return Get() != nullptr;
	}

	static inline IBackChannelTransport* Get(void)
	{
		return FModuleManager::LoadModulePtr<IBackChannelTransport>("BackChannel");
	}

	virtual TSharedPtr<IBackChannelSocketConnection> CreateConnection(const int32 Type) = 0;

public:

	static UE_API const int TCP;

protected:

	IBackChannelTransport() {}
	virtual ~IBackChannelTransport() = default;
};

#undef UE_API
