// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPixelCaptureBuffer.h"

#define UE_API PIXELCAPTURE_API

/**
 * Buffer class for holding BGRA frame data.
 */
class FPixelCaptureBufferBGRA : public IPixelCaptureBuffer
{
public:
	/**
	 * Create an empty buffer of the specified size.
	 */
	UE_API FPixelCaptureBufferBGRA(int InWidth, int InHeight);

	FPixelCaptureBufferBGRA(const FPixelCaptureBufferBGRA& Other) = default;
	virtual	~FPixelCaptureBufferBGRA() = default;

	/**
	 * Get the width of the frame
	 */
	virtual int32 GetWidth() const override { return Width; }

	/**
	 * Get the height of the frame
	 */
	virtual int32 GetHeight() const override { return Height; }

	/**
	 * Get the Buffer format
	 */
	virtual int32 GetFormat() const override { return PixelCaptureBufferFormat::FORMAT_BGRA; };

	/**
	 * Gets a const pointer to the beginning of entire buffer for reading.
	 */
	UE_API virtual const uint8_t* GetData() const override;

	/**
	 * Gets a pointer to the beginning of the entire buffer for editing.
	 */
	UE_API virtual uint8_t*  GetMutableData() override;

	/**
	 * Gets the total size of this buffer.
	 */
	virtual int64 GetSize() const override { return Data.Num(); }

	/**
	 * Copies the given buffer into this buffer. Supplied so copies
	 * can be explicit in code where we want to be verbose.
	 */
	void Copy(const FPixelCaptureBufferBGRA& Other) { *this = Other; }

private:
	int Width = 0;
	int Height = 0;
    
	TArray<uint8_t> Data;
};
#undef UE_API