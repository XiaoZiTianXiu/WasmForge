// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Video/VideoDecoder.h"

/*
 * Configuration settings for VP8 decoders.
 */
struct FVideoDecoderConfigVP8 : public FVideoDecoderConfig
{
	int32 NumberOfCores = 0;

	FVideoDecoderConfigVP8(EAVPreset Preset = EAVPreset::Default)
		: FVideoDecoderConfig(Preset)
	{
	}
};

DECLARE_TYPEID(FVideoDecoderConfigVP8, AVCODECSCORE_API);
