// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPixelCaptureOutputFrame.h"
#include "PixelCaptureBufferBGRA.h"

/**
 * A basic output frame from the Capture system that wraps a BGRA buffer.
 */
class FPixelCaptureOutputFrameBGRA : public IPixelCaptureOutputFrame
{
public:
	FPixelCaptureOutputFrameBGRA(TSharedPtr<FPixelCaptureBufferBGRA> InBGRABuffer)
		: BGRABuffer(InBGRABuffer)
	{
	}
	virtual ~FPixelCaptureOutputFrameBGRA() = default;

	virtual int32						   GetWidth() const override { return BGRABuffer->GetWidth(); }
	virtual int32						   GetHeight() const override { return BGRABuffer->GetHeight(); }

	TSharedPtr<FPixelCaptureBufferBGRA> GetBGRABuffer() const { return BGRABuffer; }
	void								SetBGRABuffer(TSharedPtr<FPixelCaptureBufferBGRA> InBGRABuffer) { BGRABuffer = InBGRABuffer; }

private:
	TSharedPtr<FPixelCaptureBufferBGRA> BGRABuffer;
};