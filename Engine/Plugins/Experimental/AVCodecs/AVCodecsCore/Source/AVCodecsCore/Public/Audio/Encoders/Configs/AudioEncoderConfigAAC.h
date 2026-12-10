// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Audio/AudioEncoder.h"

/*
 * Configuration settings for AAC encoders.
 */
struct FAudioEncoderConfigAAC : public FAudioEncoderConfig
{
public:
	FAudioEncoderConfigAAC(EAVPreset Preset = EAVPreset::Default)
		: FAudioEncoderConfig(Preset)
	{
	}
};

DECLARE_TYPEID(FAudioEncoderConfigAAC, AVCODECSCORE_API);
