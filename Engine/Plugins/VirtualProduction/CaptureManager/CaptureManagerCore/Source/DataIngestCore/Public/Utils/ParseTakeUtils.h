// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Timecode.h"
#include "Misc/FrameRate.h"

#include "Containers/UnrealString.h"

namespace UE::CaptureManager
{

/** Parse timecode from string. */
DATAINGESTCORE_API FTimecode ParseTimecode(const FString& InTimecodeString);

/** Parse frame rate from double. */
DATAINGESTCORE_API FFrameRate ParseFrameRate(double InFrameRate);

}