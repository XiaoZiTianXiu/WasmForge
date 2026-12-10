// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WmfPrivate.h"

#include "HAL/ThreadSafeBool.h"
#include "MediaPacket.h"

class FWmfRingBuffer
{
public:
	FTimespan GetMaxDuration() const
	{
		return MaxDuration;
	}

	void SetMaxDuration(FTimespan InMaxDuration)
	{
		MaxDuration = InMaxDuration;
	}

	FTimespan GetDuration() const;

	void PauseCleanup(bool bPause);

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	void Push(AVEncoder::FMediaPacket&& Sample);

	TArray<AVEncoder::FMediaPacket> GetCopy();
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	void Reset();

private:
	void Cleanup();

private:
	FTimespan MaxDuration = 0;
	FCriticalSection Mutex;
	FThreadSafeBool bCleanupPaused = false;

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	TArray<AVEncoder::FMediaPacket> Samples;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
};

