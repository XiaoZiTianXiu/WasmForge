// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FRHITexture;

/**
 * The still the web shows while a punch hides (canvas motion, a popup over it), captured without stopping the
 * editor. Read back with rendering flushed and encoded on the game thread, a 4K video frame took about 120 ms, and
 * the web refreshes the still every 1.5 s: a hitch in everything the editor was playing. Here the copy is a GPU
 * readback polled from the core ticker, and the format conversion, downscale and JPEG encoding run on a worker
 * thread, reading the mapped copy directly. The caller is answered when the still is ready. Both punch tiers use it:
 * the video's media texture and the 3D viewport's render target. It polls itself, so a capture finishes even when
 * its owner stops ticking (a 3D punch ticks only while painted, and it hides exactly when the still is needed).
 */
class FUnrealCanvasPunchFrameCapture
{
public:
	FUnrealCanvasPunchFrameCapture();

	/** Answers any caller still waiting with "", so a promise on the page never hangs on a tier that went away. */
	~FUnrealCanvasPunchFrameCapture();

	/**
	 * Captures the texture `GetSource` returns and calls `Done` on the game thread with a JPEG data URL, or "" when
	 * there is nothing to capture. A request while one runs joins it. `GetSource` runs on the render thread (null
	 * for none), and what it reads must outlive the render commands queued now: a texture or a viewport released
	 * through the render thread does. `RotationCCW` turns the still upright, for a
	 * clip whose texture is stored turned (UnrealCanvasPunchVideoRotation).
	 */
	void Request(TFunction<FRHITexture*()> GetSource, TFunction<void(const FString&)> Done, int32 RotationCCW = 0);

	struct FShared;

private:
	TSharedRef<FShared, ESPMode::ThreadSafe> Shared;
};
