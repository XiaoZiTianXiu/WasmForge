// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OnlineBase.h"

static TAutoConsoleVariable<int32> CVarBuildIdOverride(
TEXT("buildidoverride"),
0,
TEXT("Sets build id used for matchmaking "));

TAutoConsoleVariable<int32>& GetBuildIdOverrideCVar()
{
	return CVarBuildIdOverride;
}
