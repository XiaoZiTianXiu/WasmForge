// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Audio/SimpleAudio.h"

#include "Audio/Encoders/Configs/AudioEncoderConfigAAC.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SimpleAudio)

ESimpleAudioCodec USimpleAudioHelper::GuessCodec(TSharedRef<FAVInstance> const& Instance)
{
	if (Instance->Has<FAudioEncoderConfigAAC>())
	{
		return ESimpleAudioCodec::AAC;
	}

	return ESimpleAudioCodec::AAC;
}
