// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Templates/UniquePtr.h"

class FDisplayClusterRemoteControlInterceptor;


/**
 * Remote control interceptor module
 */
class FDisplayClusterRemoteControlInterceptorModule :
	public IModuleInterface
{
public:
	//////////////////////////////////////////////////////////////////////////////////////////////
	// IModuleInterface
	//////////////////////////////////////////////////////////////////////////////////////////////
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** The loaded module, or null. */
	static FDisplayClusterRemoteControlInterceptorModule* GetPtr();

	/** The interceptor while it intercepts Remote Control commands (render nodes of a cluster session), or null. */
	const FDisplayClusterRemoteControlInterceptor* GetActiveInterceptor() const;

private:
	// RC Interceptor feature instance
	TUniquePtr<FDisplayClusterRemoteControlInterceptor> Interceptor;

	// Whether Interceptor is registered as the Remote Control interception feature
	bool bInterceptorRegistered = false;
};
