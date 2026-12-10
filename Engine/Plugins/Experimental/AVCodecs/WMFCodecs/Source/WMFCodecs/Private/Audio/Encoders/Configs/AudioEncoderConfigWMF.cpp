// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Audio/Encoders/Configs/AudioEncoderConfigWMF.h"

THIRD_PARTY_INCLUDES_START
#include "Windows/AllowWindowsPlatformTypes.h"
#include <wmcodecdsp.h>
#include "Windows/HideWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_END

#include "Audio/Encoders/Configs/AudioEncoderConfigAAC.h"

REGISTER_TYPEID(FAudioEncoderConfigWMF);

template <>
DLLEXPORT FAVResult FAVExtension::TransformConfig(FAudioEncoderConfigWMF& OutConfig, FAudioEncoderConfigAAC const& InConfig)
{
	OutConfig.CodecType = __uuidof(AACMFTEncoder);

	return EAVResult::Success;
}
