// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FractureToolDelegates.h"

/** Return a single FFractureToolDelegates object */
FFractureToolDelegates& FFractureToolDelegates::Get()
{
	// return the singleton object
	static FFractureToolDelegates Singleton;
	return Singleton;
}

