// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BackChannel/Types.h"

/**
 * Declares the interface for a BackChannel connection
 */
class IBackChannelConnection
{
public:

	virtual ~IBackChannelConnection() = default;

	virtual FString GetProtocolName() const = 0;

	virtual TBackChannelSharedPtr<IBackChannelPacket> CreatePacket() = 0;

	virtual int SendPacket(const TBackChannelSharedPtr<IBackChannelPacket>& Packet) = 0;

	/* Bind a delegate to a message address */
	virtual FDelegateHandle AddRouteDelegate(FStringView Path, FBackChannelRouteDelegate::FDelegate Delegate) = 0;

	/* Remove a delegate handle */
	virtual void RemoveRouteDelegate(FStringView Path, FDelegateHandle& InHandle) = 0;

	/* Set the specified send and receive buffer sizes, if supported */
	virtual void SetBufferSizes(int32 DesiredSendSize, int32 DesiredReceiveSize) = 0;
};
