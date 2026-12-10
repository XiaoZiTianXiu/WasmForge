// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/GenericPlatformHttp.h"

class FHttpManager;
class IHttpRequest;

/**
 * Platform specific Http implementations: requests go through the browser's fetch()
 */
class FWasmPlatformHttp : public FGenericPlatformHttp
{
public:
	/**
	 * Creates a platform-specific HTTP manager, whose HTTP thread runs an event loop that reads the fetch() results
	 */
	static HTTP_API FHttpManager* CreatePlatformHttpManager();

	/**
	 * Creates a new Http request instance for the current platform
	 *
	 * @return request object
	 */
	static HTTP_API IHttpRequest* ConstructRequest();
};

typedef FWasmPlatformHttp FPlatformHttp;
