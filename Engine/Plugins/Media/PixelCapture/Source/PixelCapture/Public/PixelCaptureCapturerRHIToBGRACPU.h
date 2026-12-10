// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelCaptureCapturer.h"
#include "RHI.h"
#include "RHIGPUReadback.h"

#define UE_API PIXELCAPTURE_API

/**
 * A basic capturer that will capture RHI texture frames to BGRA buffers
 * utilizing cpu functions. Involves CPU readback of GPU textures and processing
 * of that readback data. Input: FPixelCaptureInputFrameRHI Output:
 * FPixelCaptureOutputFrameBGRA
 */
class FPixelCaptureCapturerRHIToBGRACPU : public FPixelCaptureCapturer, public TSharedFromThis<FPixelCaptureCapturerRHIToBGRACPU>
{
public:
	static UE_API TSharedPtr<FPixelCaptureCapturerRHIToBGRACPU> Create(FPixelCaptureCapturerConfig Config = {});
	UE_API virtual ~FPixelCaptureCapturerRHIToBGRACPU();

protected:
	virtual FString							 GetCapturerName() const override { return "RHIToBGRACPU"; }
	UE_API virtual void						 Initialize(int32 InputWidth, int32 InputHeight) override;
	UE_API virtual IPixelCaptureOutputFrame* CreateOutputBuffer(int32 InputWidth, int32 InputHeight) override;
	UE_API virtual void						 BeginProcess(const IPixelCaptureInputFrame& InputFrame, TSharedPtr<IPixelCaptureOutputFrame> OutputBuffer) override;

private:
	UE_API FPixelCaptureCapturerRHIToBGRACPU(FPixelCaptureCapturerConfig& Config);

	FTextureRHIRef					   StagingTexture;
	TSharedPtr<FRHIGPUTextureReadback> TextureReader;
	UE_API void						   CheckComplete(TSharedPtr<IPixelCaptureOutputFrame> OutputBuffer);
	UE_API void						   OnRHIStageComplete(TSharedPtr<IPixelCaptureOutputFrame> OutputBuffer);
};

#undef UE_API