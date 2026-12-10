// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

class PIXELSTREAMING_API IPixelStreamingAudioInput
{
public:
	IPixelStreamingAudioInput(){};
	virtual ~IPixelStreamingAudioInput(){};

    /* Pushes audio, which must match the underlying sample rate/num channels of the mixer. */
    virtual void PushAudio(const float* InBuffer, int32 NumSamples, int32 NumChannels, int32 SampleRate) = 0;
};
