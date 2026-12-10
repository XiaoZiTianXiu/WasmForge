// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreaming2InputEnums.h"

#include "Containers/Array.h"

/**
 * A message that is sent over the Pixel Streaming data channel.
 */
class IPixelStreaming2InputMessage
{
public:
	/**
	 * Gets the human readable identifier of the message
	 * @return The name of the message
	 */
	virtual FString GetName() const = 0;

	/**
	 * Gets the id of the message.
	 * Note: All messages required a unique id.
	 * @return The id of the message.
	 */
	virtual uint8 GetID() const = 0;

	/**
	 * Get the message structure, e.g. the array of types that make up this message.
	 * Note: The types are packed tightly and sent in a byte buffer.
	 * @return The structure of the message.
	 */
	virtual TArray<EPixelStreaming2MessageTypes> GetStructure() const = 0;
};
