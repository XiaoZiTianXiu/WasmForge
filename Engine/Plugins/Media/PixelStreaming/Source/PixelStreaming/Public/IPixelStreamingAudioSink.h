// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreamingWebRTCIncludes.h"

class IPixelStreamingAudioConsumer;

// Interface for a sink that collects audio coming in from the browser and passes into into UE's audio system.
class PIXELSTREAMING_API IPixelStreamingAudioSink : public webrtc::AudioTrackSinkInterface
{
public:
	IPixelStreamingAudioSink() {}
	virtual ~IPixelStreamingAudioSink() {}
	virtual void AddAudioConsumer(IPixelStreamingAudioConsumer* AudioConsumer) = 0;
	virtual void RemoveAudioConsumer(IPixelStreamingAudioConsumer* AudioConsumer) = 0;
	virtual bool HasAudioConsumers() = 0;
};