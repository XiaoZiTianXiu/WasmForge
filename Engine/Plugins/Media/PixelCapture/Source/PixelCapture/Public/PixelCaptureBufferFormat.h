// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

/**
 * This is a list of all internal buffer formats supported by Pixel Capture. To implement
 * your own buffer format value you must start your values at FORMAT_USER.
 */
namespace PixelCaptureBufferFormat
{
	static const int32 FORMAT_UNKNOWN = 0;
	static const int32 FORMAT_RHI = 1;
	static const int32 FORMAT_I420 = 2;
	static const int32 FORMAT_NV12 = 3;
	static const int32 FORMAT_P010 = 4;
	static const int32 FORMAT_I010 = 5;
	static const int32 FORMAT_BGRA = 6;

	static const int32 FORMAT_USER = 128;
} // namespace PixelCaptureBufferFormat
