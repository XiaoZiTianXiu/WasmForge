// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/PlatformMath.h"

THIRD_PARTY_INCLUDES_START
#include <SDL3/SDL_audio.h>
THIRD_PARTY_INCLUDES_END

class FString;
struct FTimespan;


class FWebMAudioBackendSDL
{
public:

	enum class EStreamState
	{
		NewMovie,
		ResumeAfterPause
	};

	FWebMAudioBackendSDL();
	virtual ~FWebMAudioBackendSDL();

	//~ IWebMAudioBackend interface
	virtual bool InitializePlatform();
	virtual void ShutdownPlatform();
	virtual bool StartStreaming(int32 SampleRate, int32 NumOfChannels, EStreamState StreamState);
	virtual void StopStreaming();
	virtual bool SendAudio(const FTimespan& Timespan, const uint8* Buffer, size_t BufferSize);

	virtual void Pause(bool bPause);
	virtual bool IsPaused() const;
	virtual void Tick(float DeltaTime);
	virtual FString GetDefaultDeviceName();

protected:
	SDL_AudioStream* AudioStream;
	bool bSDLInitialized;

	/** Whether we're pausing playing back sound. */
	bool bPaused;
};
