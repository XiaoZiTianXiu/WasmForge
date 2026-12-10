// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EpicRtcVideoBuffer.h"
#include "Video/Resources/VideoResourceRHI.h"

namespace UE::PixelStreaming2
{
	class FEpicRtcVideoBufferRHI : public FEpicRtcVideoBuffer
	{
	public:
		FEpicRtcVideoBufferRHI(TSharedPtr<FVideoResourceRHI> VideoResourceRHI)
			: VideoResourceRHI(VideoResourceRHI)
		{
			VideoResourceRHI->SetUsing(true);
		}

		virtual ~FEpicRtcVideoBufferRHI()
		{
			VideoResourceRHI->SetUsing(false);
		}

	public:
		// Begin FEpicRtcVideoBuffer
		virtual int32 GetBufferFormat() override
		{
			return PixelCaptureBufferFormat::FORMAT_RHI;
		}
		// End FEpicRtcVideoBuffer

		// Begin EpicRtcVideoBufferInterface
		virtual void* GetData() override
		{
			return nullptr;
		}

		virtual int GetWidth() override
		{
			return VideoResourceRHI->GetDescriptor().Width;
		}

		virtual int GetHeight() override
		{
			return VideoResourceRHI->GetDescriptor().Height;
		}
		// End EpicRtcVideoBufferInterface

		TSharedPtr<FVideoResourceRHI> GetVideoResource()
		{
			return VideoResourceRHI;
		}

	public:
		// Begin EpicRtcRefCountInterface
		EPICRTC_REFCOUNT_INTERFACE_IN_PLACE
		// End EpicRtcRefCountInterface

	private:
		TSharedPtr<FVideoResourceRHI> VideoResourceRHI;
	};
} // namespace UE::PixelStreaming2