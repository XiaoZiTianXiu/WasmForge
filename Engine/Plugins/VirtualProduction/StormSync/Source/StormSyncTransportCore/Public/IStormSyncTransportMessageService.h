// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

struct FMessageEndpointBuilder;

/**
 * Interface for message services
 *
 * They are typically created within a IStormSyncTransportLocalEndpoint derived class, from local endpoints' InitializeMessaging() post constructor time.
 */
class IStormSyncTransportMessageService : public TSharedFromThis<IStormSyncTransportMessageService, ESPMode::ThreadSafe>
{
public:
	/** Virtual destructor */
	virtual ~IStormSyncTransportMessageService() = default;
	
	/** This lets child classes the opportunity to add custom message handlers to the endpoint builder */
	virtual void InitializeMessageEndpoint(FMessageEndpointBuilder& InEndpointBuilder) = 0;
};
