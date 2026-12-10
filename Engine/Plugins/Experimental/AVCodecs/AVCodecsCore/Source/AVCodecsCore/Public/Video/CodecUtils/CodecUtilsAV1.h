// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Utils/BitstreamReader.h"

#include "AVResult.h"
#include "Video/VideoPacket.h"

enum class EAV1Profile : uint8
{
    Auto,
    Main,
    // We currently don't support these other profiles
    // High,
    // Professional,
	MAX
};