// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class IWebAuth;

/**
 * Null implementation of Web Authentication
 */
class FNullPlatformWebAuth
{
public:
	/**
	 * Creates a platform-specific WebAuth.
	 *
	 * @return nullptr if no implementation is available
	 */
	static IWebAuth* CreatePlatformWebAuth()
	{
		return nullptr;
	}
};


typedef FNullPlatformWebAuth FPlatformWebAuth;

