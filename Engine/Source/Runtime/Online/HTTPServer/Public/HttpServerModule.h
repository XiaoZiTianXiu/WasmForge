// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "HAL/Platform.h"
#include "Logging/LogMacros.h"
#include "Misc/CoreMisc.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

class FHttpListener;
class IHttpRouter;
class FHttpServerModuleImpl;

DECLARE_LOG_CATEGORY_EXTERN(LogHttpServerModule, Log, All);

/**
 * Module for HtttpServer Implementation
 */
class FHttpServerModule : 
	public IModuleInterface
	,public FTSTickerObjectBase
{

public:
	FHttpServerModule();
	~FHttpServerModule();

	/**
	 * Checks to see if this module is loaded and ready.  It is only valid to call Get() if IsAvailable() returns true.
	 *
	 * @return True if the module is loaded and ready to use
	 */
	HTTPSERVER_API static bool IsAvailable();

	/**
	 * Singleton-like access to this module's interface.  This is just for convenience!
	 * Beware of calling this during the shutdown phase, though.  Your module might have been unloaded already.
	 *
	 * @return Returns singleton instance, loading the module on demand if needed
	 */
	HTTPSERVER_API static FHttpServerModule& Get();

	/**
	 * Per-port-binding access to an http router
	 *
	 * @param  Port The listener's bound port
	 * @param  bFailOnBindFailure if true, return nullptr if we fail to bind/listen on the given port
	 * @return An IHttpRouter instance that can be leveraged to respond to HTTP requests
	 */
	HTTPSERVER_API TSharedPtr<IHttpRouter> GetHttpRouter(uint32 Port, bool bFailOnBindFailure = false);

	/** Starts only this port's listener and returns its router, or nullptr on failure. Keeps the router and routes on failure. All routes registered on this shared port become active. Callers coordinate port ownership. Game thread only. */
	HTTPSERVER_API TSharedPtr<IHttpRouter> StartListener(uint32 Port);

	/** Closes this port's listener and accepted connections immediately for all callers, keeping its router and routes. Also closes connections left by StopAllListeners. StartAllListeners or GetHttpRouter with global startup enabled can restart the port. GetHttpRouter(Port, false) replaces the stopped router in that mode. Unknown ports have no effect. Game thread only. */
	HTTPSERVER_API void StopListener(uint32 Port);

	/** Returns true if this port's registered listener is listening and owns Router. Does not start or create a listener. Game thread only. */
	HTTPSERVER_API bool IsListening(uint32 Port, const TSharedPtr<IHttpRouter>& Router) const;

	/**
	 * UE 5.9: pins the bind address of the listener on Port over [HTTPServer.Listeners] in the ini (for example
	 * "127.0.0.1" for a server that must stay loopback-only whatever DefaultBindAddress says). Applies to listeners
	 * created afterwards. An empty address removes the pin. Game thread only.
	 */
	HTTPSERVER_API void SetListenerBindAddress(uint32 Port, const FString& BindAddress);

	/**
	 * FTSTicker callback
	 * 
	 * @param DeltaTime  The time in seconds since the last tick
	 * @return           false if no longer needs ticking, true otherwise
	 */
	 bool Tick(float DeltaTime) override;

	 /**
	  * Ticks only the listener on Port, for use while the core ticker is stalled (e.g. a modal loop).
	  * Every handler on this port's router may run, including other modules'; the caller must ensure that is safe.
	  * Game thread only. Runs in addition to the module tick.
	  *
	  * @param Port       The listener's bound port
	  * @param DeltaTime  The time in seconds since the last tick
	  */
	 UE_INTERNAL HTTPSERVER_API void TickListener(uint32 Port, float DeltaTime);

	 /**
	  * Starts all listeners, including listeners stopped through StopListener.
	  */
	 HTTPSERVER_API void StartAllListeners();

	 /**
	  * Stops all listeners
	  */
	 HTTPSERVER_API void StopAllListeners();

	 /**
	  * Determines if any listeners are pending operations
	  *
	  * @return true if there are pending listeners, false otherwise
	  */
	 HTTPSERVER_API bool HasPendingListeners() const;

	// IModuleInterface

	/**
	 * Called when voice module is loaded
	 * Initialize platform specific parts of template handling
	 */
	virtual void StartupModule() override;
	
	/**
	 * Called when voice module is unloaded
	 * Shutdown platform specific parts of template handling
	 */
	virtual void ShutdownModule() override;

private:

	/** Singleton Instance */
	static FHttpServerModule* Singleton;

	FHttpServerModuleImpl* Impl;
};

