// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineAsyncTaskManager.h"

/**
 *	Null version of the async task manager to register the various Null callbacks with the engine
 */
class FOnlineAsyncTaskManagerNull : public FOnlineAsyncTaskManager
{
protected:

	/** Cached reference to the main online subsystem */
	class FOnlineSubsystemNull* NullSubsystem;

public:

	FOnlineAsyncTaskManagerNull(class FOnlineSubsystemNull* InOnlineSubsystem)
		: NullSubsystem(InOnlineSubsystem)
	{
	}

	~FOnlineAsyncTaskManagerNull() = default; 

	// FOnlineAsyncTaskManager
	virtual void OnlineTick() override;
};
