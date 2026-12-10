// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMessageContext.h"

class IAvaRundownServer
{
public:
	virtual ~IAvaRundownServer() = default;
	
	/** Returns the server's name. */
	virtual const FString& GetName() const = 0;

	/** Returns the endpoint's message address. */
	virtual const FMessageAddress& GetMessageAddress() const = 0;

	/** Returns the list of connected client addresses. */
	virtual TArray<FMessageAddress> GetClientAddresses() const = 0;
};