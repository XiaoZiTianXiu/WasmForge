// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"


#if PLATFORM_WINDOWS
#	define SWITCHBOARD_LISTENER_AUTOLAUNCH 1
#else
#	define SWITCHBOARD_LISTENER_AUTOLAUNCH 0
#endif


struct FLogCategoryBase;


namespace UE::SwitchboardListener::Autolaunch
{
#if SWITCHBOARD_LISTENER_AUTOLAUNCH
	SWITCHBOARDCOMMON_API FString GetInvocation(FLogCategoryBase& InLogCategory);
	SWITCHBOARDCOMMON_API FString GetInvocationExecutable(FLogCategoryBase& InLogCategory);
	SWITCHBOARDCOMMON_API bool SetInvocation(const FString& InNewInvocation, FLogCategoryBase& InLogCategory);
	SWITCHBOARDCOMMON_API bool RemoveInvocation(FLogCategoryBase& InLogCategory);
#endif // #if SWITCHBOARD_LISTENER_AUTOLAUNCH
}
