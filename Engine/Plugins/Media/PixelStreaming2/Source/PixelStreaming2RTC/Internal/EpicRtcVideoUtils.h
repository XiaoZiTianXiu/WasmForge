// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UtilsVideo.h"

#include "epic_rtc/core/video/video_common.h"

namespace UE::PixelStreaming2
{   
    inline EpicRtcVideoCodec ToEpicRtcVideoCodec(EVideoCodec Codec)
	{
        switch (Codec)
		{
            case EVideoCodec::VP8:
                return EpicRtcVideoCodec::VP8;
			case EVideoCodec::VP9:
                return EpicRtcVideoCodec::VP9;
			case EVideoCodec::H264:
                return EpicRtcVideoCodec::H264;
			case EVideoCodec::AV1:
                return EpicRtcVideoCodec::AV1;
			default:
                checkNoEntry();
                return EpicRtcVideoCodec::Unknown;
		}
	}
}