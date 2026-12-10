// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IStormSyncTransportLocalEndpoint.h"

struct FIPv4Endpoint;

/** Local Endpoint interface for Storm Sync Server */
class IStormSyncTransportServerLocalEndpoint : public IStormSyncTransportLocalEndpoint
{
public:
	/** Returns endpoint address tcp server is currently listening on (ip:port), empty string otherwise (if not active / listening) */
	virtual FString GetTcpServerEndpointAddress() const = 0;

	/** Returns whether underlying FTcpListener has been created, is currently active and listening for incoming connections */
	virtual bool IsTcpServerActive() const = 0;

	/** Start TCP server and start listening with passed in endpoint */
	virtual bool StartTcpListener(const FIPv4Endpoint& InEndpoint) = 0;
	
	/** Start TCP server and start listening with configured endpoint in project settings */
	virtual bool StartTcpListener() = 0;
};
