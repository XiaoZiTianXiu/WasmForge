// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/Platform.h"

#if PLATFORM_LINUX

#include "RtpDecoderCpuBuffer.h"

void RtspMedia::PopulateCpuBuffer(FElectraTextureSample* InTextureSample, const TSharedPtr<IElectraDecoderVideoOutput>& InVideoOutput)
{
	// Linux already populates Buffer via SetupOutputTextureSample, nothing to do
}

#endif // PLATFORM_LINUX
