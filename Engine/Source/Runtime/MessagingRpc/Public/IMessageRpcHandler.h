// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class IMessageContext;
class IMessageRpcReturn;


/**
 * Interface for RPC request handlers.
 */
class IMessageRpcHandler
{
public:

	/**
	 * Handle an RPC request.
	 *
	 * @param Context The context of the RPC request message.
	 * @return An object for the pending RPC return value.
	 */
	virtual TSharedRef<IMessageRpcReturn> HandleRequest(const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context) = 0;

public:

	/** Virtual destructor. */
	virtual ~IMessageRpcHandler() = default;
};
