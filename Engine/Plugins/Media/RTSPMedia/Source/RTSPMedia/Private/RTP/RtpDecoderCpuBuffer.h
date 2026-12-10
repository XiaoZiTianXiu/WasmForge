// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FElectraTextureSample;
class IElectraDecoderVideoOutput;

namespace RtspMedia
{
	/**
	 * Populates FElectraTextureSample::Buffer with NV12 pixel data for CPU access.
	 * Called after SetupOutputTextureSample succeeds. The GPU rendering path is unaffected.
	 *
	 * Platform behavior:
	 * - macOS/iOS: Locks the CVPixelBuffer and copies Y + CbCr planes
	 * - Windows: Extracts MFSample via GetPlatformOutputHandle and copies via Lock2D
	 * - Linux: No-op (SetupOutputTextureSample already populates Buffer)
	 */
	void PopulateCpuBuffer(FElectraTextureSample* InTextureSample, const TSharedPtr<IElectraDecoderVideoOutput>& InVideoOutput);
}
