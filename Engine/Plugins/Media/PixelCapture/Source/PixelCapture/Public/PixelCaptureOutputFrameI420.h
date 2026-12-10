// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPixelCaptureOutputFrame.h"
#include "PixelCaptureBufferI420.h"

/**
 * A basic output frame from the Capture system that wraps a I420 buffer.
 */
class FPixelCaptureOutputFrameI420 : public IPixelCaptureOutputFrame
{
public:
	FPixelCaptureOutputFrameI420(TSharedPtr<FPixelCaptureBufferI420> InI420Buffer)
		: I420Buffer(InI420Buffer)
	{
	}
	virtual ~FPixelCaptureOutputFrameI420() = default;

	virtual int32 GetWidth() const override { return I420Buffer->GetWidth(); }
	virtual int32 GetHeight() const override { return I420Buffer->GetHeight(); }

	TSharedPtr<FPixelCaptureBufferI420> GetI420Buffer() const { return I420Buffer; }
	void SetI420Buffer(TSharedPtr<FPixelCaptureBufferI420> InI420Buffer) { I420Buffer = InI420Buffer; }

private:
	TSharedPtr<FPixelCaptureBufferI420> I420Buffer;
};
