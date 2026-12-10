// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"

enum class EDisplayOutputFormat;

namespace UE::SceneCaptureToolset
{
	bool IsSupportedHDRFramebufferFormat(EDisplayOutputFormat OutputFormat);

	/** Decodes using the engine screenshot path, then quantizes to sRGB8. Out-of-range channels are clipped. */
	bool ConvertHDRFramebufferToSDR(
		TArray<FLinearColor>& Pixels,
		FIntPoint Dimensions,
		EDisplayOutputFormat OutputFormat,
		TArray<FColor>& OutPixels);
}
