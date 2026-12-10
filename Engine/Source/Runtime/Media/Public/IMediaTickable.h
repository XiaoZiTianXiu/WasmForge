// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


/**
 * Interface for objects that can be ticked from the high-frequency media thread.
 */
class IMediaTickable
{
public:

	/** Tick the object. */
	virtual void TickTickable() = 0;

public:

	/** Virtual destructor. */
	virtual ~IMediaTickable() = default;
};
