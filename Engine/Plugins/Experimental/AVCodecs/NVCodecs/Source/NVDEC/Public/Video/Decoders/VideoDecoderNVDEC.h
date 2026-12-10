// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Video/VideoDecoder.h"
#include "Video/VideoResource.h"

#include "Containers/Queue.h"

#include "Video/Resources/VideoResourceCUDA.h"

#include "NVDEC.h"
#include "Video/Decoders/Configs/VideoDecoderConfigNVDEC.h"

#define UE_API NVDEC_API

class FVideoDecoderNVDEC : public TVideoDecoder<FVideoResourceCUDA, FVideoDecoderConfigNVDEC>
{
private:
	uint8 bIsOpen : 1;
	CUvideodecoder Decoder = nullptr;
	CUvideoparser Parser = nullptr;
	CUvideoctxlock CtxLock;

	struct FFrame
	{
		int32 SurfaceIndex;
		uint32 Width;
		uint32 Height;
		cudaVideoSurfaceFormat SurfaceFormat;
		
		CUVIDPROCPARAMS MapParams;
	};

	int32 FramesCount = 0;
	TQueue<FFrame> Frames;

	// Latched from the sequence header (CUVIDEOFORMAT.video_signal_description.matrix_coefficients)
	// and applied to every decoded frame's descriptor in ReceiveFrame.
	EVideoColorMatrix StreamColorMatrix = EVideoColorMatrix::Unknown;
	
public:
	FVideoDecoderNVDEC() = default;
	UE_API virtual ~FVideoDecoderNVDEC() override;

	UE_API virtual bool IsOpen() const override;
	UE_API virtual FAVResult Open(TSharedRef<FAVDevice> const& NewDevice, TSharedRef<FAVInstance> const& NewInstance) override;
	UE_API virtual void Close() override;

	UE_API bool IsInitialized() const;

	UE_API virtual FAVResult ApplyConfig() override;

	UE_API bool GetCapability(CUVIDDECODECAPS& CapsToQuery) const;

	UE_API virtual FAVResult SendPacket(FVideoPacket const& Packet) override;
	
	UE_API virtual FAVResult ReceiveFrame(TResolvableVideoResource<FVideoResourceCUDA>& InOutResource) override;

public:
	UE_API int HandleVideoSequence(CUVIDEOFORMAT *VideoFormat);
    UE_API int HandlePictureDecode(CUVIDPICPARAMS *PicParams);
    UE_API int HandlePictureDisplay(CUVIDPARSERDISPINFO *DispInfo);
};

namespace Internal 
{
    int HandleVideoSequenceCallback(void *UserData, CUVIDEOFORMAT *VideoFormat);
	int HandlePictureDecodeCallback(void *UserData, CUVIDPICPARAMS *PicParams);
	int HandlePictureDisplayCallback(void *UserData, CUVIDPARSERDISPINFO *DispInfo);
}

#undef UE_API
