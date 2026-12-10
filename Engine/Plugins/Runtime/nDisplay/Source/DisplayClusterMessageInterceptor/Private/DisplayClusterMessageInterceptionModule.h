// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

/**
 * MessageBus interception controls of the DisplayClusterMessageInterception module,
 * shared by its console commands and UDisplayClusterMessageInterceptionSubsystem.
 */
class IDisplayClusterMessageInterceptionModule : public IModuleInterface
{
public:
	/** The module, or null if it isn't loaded */
	static IDisplayClusterMessageInterceptionModule* Get()
	{
		return FModuleManager::GetModulePtr<IDisplayClusterMessageInterceptionModule>(TEXT("DisplayClusterMessageInterception"));
	}

	/** Whether this process runs an nDisplay cluster session, where interception exists */
	virtual bool IsInClusterSession() const = 0;

	/** Whether MessageBus messages are currently intercepted */
	virtual bool IsInterceptionActive() const = 0;

	/** Number of intercepted messages waiting for the other cluster nodes */
	virtual int32 GetQueuedMessageCount() const = 0;

	/** Requests interception to start at the next cluster pre-tick, once the primary node's settings arrived */
	virtual void StartInterception() = 0;

	/** Stops interception, forwards the queued messages, and cancels a pending start */
	virtual void StopInterception() = 0;
};
