// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreamingVideoInput.h"

/*
 * A Generic video input for NV12 frames
 */
class PIXELSTREAMING_API FPixelStreamingVideoInputNV12 : public FPixelStreamingVideoInput
{
public:
	FPixelStreamingVideoInputNV12() = default;
	virtual ~FPixelStreamingVideoInputNV12() = default;

protected:
	virtual TSharedPtr<FPixelCaptureCapturer> CreateCapturer(int32 FinalFormat, FIntPoint Resolution) override;
};
