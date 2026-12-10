// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Blueprints/PixelStreaming2InputComponent.h"
#include "ThreadSafeMap.h"

namespace UE::PixelStreaming2
{
	extern PIXELSTREAMING2_API TThreadSafeMap<uintptr_t, UPixelStreaming2Input*> InputComponents;
} // namespace UE::PixelStreaming2
