// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

#include "MediaStreamEnums.generated.h"

UENUM(BlueprintType)
enum class EMediaStreamPlaybackState : uint8
{
	Play,
	Pause
};

UENUM(BlueprintType)
enum class EMediaStreamPlaybackDirection : uint8
{
	Forward,
	Backward
};

UENUM(BlueprintType)
enum class EMediaStreamPlaybackSeek : uint8
{
	Previous,
	Start,
	End,
	Next
};
