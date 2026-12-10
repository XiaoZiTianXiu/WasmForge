// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// This isn't really third-party but is a convenient place

#include <android/log.h>
#include <dlfcn.h>
#include <signal.h>

__sighandler_t bsd_signal(int s, __sighandler_t f)
{
	return signal(s, f);
}
