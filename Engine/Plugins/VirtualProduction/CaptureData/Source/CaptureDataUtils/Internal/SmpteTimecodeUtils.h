// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/FrameRate.h"

namespace UE::CaptureData
{

UE_INTERNAL CAPTUREDATAUTILS_API FFrameRate EstimateSmpteTimecodeRate(const FFrameRate InMediaFrameRate);

}