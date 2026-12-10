// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreamingVideoInput.h"

/*
 * A Generic video input for RHI frames
 */
class PIXELSTREAMING_API FPixelStreamingVideoInputRHI : public FPixelStreamingVideoInput
{
public:
	FPixelStreamingVideoInputRHI() = default;
	virtual ~FPixelStreamingVideoInputRHI() = default;

protected:
	virtual TSharedPtr<FPixelCaptureCapturer> CreateCapturer(int32 FinalFormat, FIntPoint Resolution) override;
};
