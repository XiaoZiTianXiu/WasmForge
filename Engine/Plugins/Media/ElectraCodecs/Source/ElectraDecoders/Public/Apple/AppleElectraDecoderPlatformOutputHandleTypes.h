// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PixelFormat.h"
#include "IElectraTextureSampleEncoding.h"
#include "ElectraTextureSampleYUVAPlanes.h"

enum class EElectraDecoderPlatformOutputHandleType
{
	ImageBuffers,			// IElectraDecoderVideoOutputImageBuffers interface
	YUVAPlanes				// IElectraDecoderVideoOutputYUVAPlanes interface
};


class FElectraDecoderOutputSync final
{
public:
	FElectraDecoderOutputSync() = default;
	~FElectraDecoderOutputSync() = default;
};

class IElectraDecoderVideoOutputImageBuffers
{
public:
	// Return the 4cc of the codec. This determines how the rest of the information must be interpreted.
	virtual uint32 GetCodec4CC() const = 0;

	// Returns the number of separate image buffers making up the frame.
	virtual int32 GetNumberOfBuffers() const = 0;

	// Returns the n'th image buffer data address.
	virtual TSharedPtr<TArray64<uint8>, ESPMode::ThreadSafe> GetBufferDataByIndex(int32 InBufferIndex) const = 0;

	// Returns the n'th CFImageBuffer ("texture") reference.
	virtual void* GetBufferTextureByIndex(int32 InBufferIndex) const = 0;

	// Returns the n'th image buffer's GPU sync object to signal texture data as being ready to be read
	virtual bool GetBufferTextureSyncByIndex(int32 InBufferIndex, FElectraDecoderOutputSync& SyncObject) const = 0;

	// Returns the n'th image buffer format
	virtual EPixelFormat GetBufferFormatByIndex(int32 InBufferIndex) const = 0;

	// Returns the n'th image buffer encoding
	virtual EElectraTextureSamplePixelEncoding GetBufferEncodingByIndex(int32 InBufferIndex) const = 0;

	// Returns the n'th image buffer pitch
	virtual int32 GetBufferPitchByIndex(int32 InBufferIndex) const = 0;
};


class IElectraDecoderVideoOutputYUVAPlanes
{
public:
	virtual TOptional<FElectraTextureSampleYUVAPlaneDesc> GetYUVAPlaneDesc() = 0;
};
