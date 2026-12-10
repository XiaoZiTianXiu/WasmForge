// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FreezeFrame.h"

#include "ImageUtils.h"
#include "Logging.h"
#include "PixelCaptureBufferBGRA.h"
#include "PixelCaptureInputFrameRHI.h"
#include "PixelCaptureOutputFrameBGRA.h"
#include "TextureResource.h"

namespace UE::PixelStreaming2
{
	TSharedPtr<FFreezeFrame> FFreezeFrame::Create(TSharedPtr<FVideoCapturer> InVideoCapturer)
	{
		TSharedPtr<FFreezeFrame> FreezeFrame = TSharedPtr<FFreezeFrame>(new FFreezeFrame());

		InVideoCapturer->OnFramePushed.AddSP(FreezeFrame.ToSharedRef(), &FFreezeFrame::OnFramePushed);
		return FreezeFrame;
	}

	void FFreezeFrame::StartFreeze(UTexture2D* Texture)
	{
		if (!Texture)
		{
			// A frame is not supplied, so we need to get it from the video input
			// at the next opportunity and send as a JPEG.
			bCaptureNextFrame = true;
		}
		else
		{
			// A frame is supplied so immediately capture it
			if (IsInRenderingThread())
			{
				CaptureFrame(FPixelCaptureInputFrameRHI(Texture->GetResource() ? Texture->GetResource()->TextureRHI : nullptr));
			}
			else
			{
				TWeakPtr<FFreezeFrame> WeakThis = AsShared();
				ENQUEUE_RENDER_COMMAND(CaptureFreezeFrameFromTextureCommand)([WeakThis, Texture](FRHICommandListImmediate& RHICmdList) {
					if (TSharedPtr<FFreezeFrame> SharedThis = WeakThis.Pin())
					{
						SharedThis->CaptureFrame(FPixelCaptureInputFrameRHI(Texture->GetResource() ? Texture->GetResource()->TextureRHI : nullptr));
					}
				});
			}
		}
	}

	void FFreezeFrame::StopFreeze()
	{
		CachedJpegBytes.Empty();
	}

	bool FFreezeFrame::HasCachedFreezeFrame() const
	{
		return CachedJpegBytes.Num() > 0;
	}

	TArray64<uint8> FFreezeFrame::GetCachedFreezeFrame() const
	{
		return CachedJpegBytes;
	}

	void FFreezeFrame::OnFramePushed(const IPixelCaptureInputFrame& InputFrame)
	{
		if (!bCaptureNextFrame)
		{
			return;
		}

		if (InputFrame.GetType() != PixelCaptureBufferFormat::FORMAT_RHI)
		{
			UE_LOGFMT(LogPixelStreaming2RTC, Warning, "Unsupported input format for freeze frame capture. Expected a FPixelCaptureInputFrameRHI");
			return;
		}

		CaptureFrame(InputFrame);
	}

	void FFreezeFrame::CaptureFrame(const IPixelCaptureInputFrame& InputFrame)
	{
		if (InputFrame.GetWidth() != LastFrameWidth || InputFrame.GetHeight() != LastFrameHeight)
		{
			FrameCapturer = FPixelCaptureCapturerRHIToBGRACPU::Create({ .OutputResolution = FIntPoint(InputFrame.GetWidth(), InputFrame.GetHeight()), .bIsSRGB = false });
			FrameCapturer->OnComplete.AddSP(this, &FFreezeFrame::OnCaptureComplete);
		}

		LastFrameWidth = InputFrame.GetWidth();
		LastFrameHeight = InputFrame.GetHeight();

		FrameCapturer->Capture(InputFrame);
	}

	void FFreezeFrame::OnCaptureComplete()
	{
		TSharedPtr<IPixelCaptureOutputFrame> OutputFrame = FrameCapturer->ReadOutput();
		if (!OutputFrame)
		{
			return;
		}

		// Only reset CaptureNextFrame once we've successfully read the output, otherwise we might end up in a state where we fail to capture a frame but also never try to capture again.
		bCaptureNextFrame = false;

		TSharedPtr<FPixelCaptureOutputFrameBGRA> BGRAFrame = StaticCastSharedPtr<FPixelCaptureOutputFrameBGRA>(OutputFrame);
		TSharedPtr<FPixelCaptureBufferBGRA>		 BGRABuffer = BGRAFrame->GetBGRABuffer();
		if (!BGRABuffer)
		{
			UE_LOGFMT(LogPixelStreaming2RTC, Error, "Failed to get BGRA buffer from output frame for freeze frame capture");
			return;
		}

		TArray<FColor> PixelArr((FColor*)BGRABuffer->GetData(), BGRABuffer->GetWidth() * BGRABuffer->GetHeight());
		FIntRect	   Rect(0, 0, BGRAFrame->GetWidth(), BGRAFrame->GetHeight());

		TArray64<uint8> JpegBytes;
		bool bSuccess = FImageUtils::CompressImage(JpegBytes, TEXT("jpeg"), FImageView(PixelArr.GetData(), Rect.Width(), Rect.Height()), 100);

		if (bSuccess)
		{
			CachedJpegBytes = JpegBytes;
			OnFreezeFrameReady.Broadcast(JpegBytes);
		}
		else
		{
			UE_LOGF(LogPixelStreaming2RTC, Error, "JPEG image wrapper failed to accept frame data");
		}
	}

} // namespace UE::PixelStreaming2