// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"

namespace UE::PixelStreaming2
{
	PIXELSTREAMING2SERVERS_API extern int GetNextAvailablePort(TOptional<int> StartingPort = FNullOpt(0));
} // namespace UE::PixelStreaming2
