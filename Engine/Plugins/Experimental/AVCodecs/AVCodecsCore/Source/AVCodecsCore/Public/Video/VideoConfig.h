// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AVCoder.h"

#include "VideoConfig.generated.h"

UENUM()
enum class EVideoCodec : uint8
{
	Undefined,
	H264,
	H265,
	VP8,
	VP9,
	AV1,
	MAX
};

struct FVideoConfig : public FAVConfig
{
	FVideoConfig(EAVPreset Preset = EAVPreset::Default)
		: FAVConfig(Preset)
		, Codec(EVideoCodec::Undefined)
	{
	}

	EVideoCodec Codec;
};