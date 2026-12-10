// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Video/VideoEncoder.h"
#include "Video/CodecUtils/CodecUtilsH265.h"

/*
 * Configuration settings for H265 encoders.
 */
struct FVideoEncoderConfigH265 : public FVideoEncoderConfig
{
	EH265Profile Profile = EH265Profile::Main;

	bool RepeatSPSPPS = false;
	
	int32 IntraRefreshPeriodFrames = 0;
	int32 IntraRefreshCountFrames = 0;

	FVideoEncoderConfigH265(EAVPreset Preset = EAVPreset::Default)
		: FVideoEncoderConfig(Preset)
	{
	}
};

DECLARE_TYPEID(FVideoEncoderConfigH265, AVCODECSCORE_API);
