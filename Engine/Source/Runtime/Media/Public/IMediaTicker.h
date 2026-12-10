// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class IMediaTickable;


/**
 * Interface for the high-frequency media ticker.
 */
class IMediaTicker
{
public:

	/**
	 * Add a media tickable object.
	 *
	 * @param Tickable The object to register.
	 * @see UnregisterTickable
	 */
	virtual void AddTickable(const TSharedRef<IMediaTickable, ESPMode::ThreadSafe>& Tickable) = 0;

	/**
	 * Remove a media tickable object.
	 *
	 * @param Tickable The object to register.
	 * @see RegisterTickable
	 */
	virtual void RemoveTickable(const TSharedRef<IMediaTickable, ESPMode::ThreadSafe>& Tickable) = 0;

public:

	/** Virtual destructor. */
	virtual ~IMediaTicker() = default;
};
