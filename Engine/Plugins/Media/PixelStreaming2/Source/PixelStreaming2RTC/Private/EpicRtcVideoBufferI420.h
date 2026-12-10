// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EpicRtcVideoBuffer.h"
#include "PixelCaptureBufferI420.h"

namespace UE::PixelStreaming2
{
	class FEpicRtcVideoBufferI420 : public FEpicRtcVideoBuffer
	{
	public:
		FEpicRtcVideoBufferI420(TSharedPtr<FPixelCaptureBufferI420> Buffer)
			: Buffer(Buffer)
		{
		}

		virtual ~FEpicRtcVideoBufferI420() = default;

	public:
		// Begin FEpicRtcVideoBuffer
		virtual int32 GetBufferFormat() override
		{
			return PixelCaptureBufferFormat::FORMAT_I420;
		}
		// End FEpicRtcVideoBuffer

		// Begin EpicRtcVideoBufferInterface
#if PLATFORM_ANDROID
		// Android uses the internal EpicRtc buffers so we report I420 format here
		virtual EpicRtcPixelFormat GetFormat() override
		{
			return EpicRtcPixelFormat::I420;
		}
#endif

		virtual void* GetData() override
		{
			return Buffer->GetMutableData();
		}

		virtual int GetWidth() override
		{
			return Buffer->GetWidth();
		}

		virtual int GetHeight() override
		{
			return Buffer->GetHeight();
		}
		// End EpicRtcVideoBufferInterface

		TSharedPtr<FPixelCaptureBufferI420> GetBuffer()
		{
			return Buffer;
		}

	private:
		TSharedPtr<FPixelCaptureBufferI420> Buffer;
	};
} // namespace UE::PixelStreaming2