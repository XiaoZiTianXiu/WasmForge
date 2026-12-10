// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/Delegate.h"

struct FGuid;
struct FIPv4Endpoint;


/**
 * Enumerates QuicClient connection state to the remote endpoint.
 */
enum class EQuicClientConnectionState : uint8
{
	/** Client connected to remote endpoint. */
	Connected,

	/** Client disconnected from remote endpoint. */
	Disconnected
};


/**
 * Delegate informing bound functions when a QuicClient
 * has connected to or disconnected from a remote endpoint (QuicServer).
 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnQuicClientConnectionChanged,
	const FGuid& /*NodeId*/, const FIPv4Endpoint& /*RemoteEndpoint*/,
	const EQuicClientConnectionState /*ConnectionState*/);

