// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Video/VideoDecoder.h"
#include "Video/CodecUtils/CodecUtilsAV1.h"

/*
 * Configuration settings for AV1 decoders.
 */
struct FVideoDecoderConfigAV1 : public FVideoDecoderConfig
{
    FVideoDecoderConfigAV1(EAVPreset Preset = EAVPreset::Default)
		: FVideoDecoderConfig(Preset)
	{
	}
};

DECLARE_TYPEID(FVideoDecoderConfigAV1, AVCODECSCORE_API);
