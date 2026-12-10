// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "GenericPlatform/GenericPlatformProcess.h"


// This class can be used as a "mixin" or subclassed from - for instance
// Linux can fully use (subclass from) this but Mac may not have all Posix 
// functionality, and it subclasses from Apple, which is shared with IOS 
// (which isn't in the PosixOS platform group)
struct FPosixOSPlatformProcess : public FGenericPlatformProcess
{
	/** FPlatformProcess API */
	static CORE_API bool IsFirstInstance();
	static CORE_API void CeaseBeingFirstInstance();
	static CORE_API TSharedPtr<IProcessSentinel> CreateProcessSentinelObject();
};
