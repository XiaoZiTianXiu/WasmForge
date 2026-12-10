// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Timecode.h"
#include "Misc/FrameRate.h"

#include "Containers/UnrealString.h"

CAPTUREDATAUTILS_API FTimecode ParseTimecode(const FString& InTimecodeString);
CAPTUREDATAUTILS_API FFrameRate ConvertFrameRate(double InFrameRate);