// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "UnrealCanvasSharedTextureOutput.h"

/**
 * Publishes the viewport stream's color frames as SharedMemoryMedia textures, so another Unreal process on the
 * same machine (UnrealCanvasApp, a second editor) draws them with a GPU copy instead of the stream's readback. The
 * frames are the ones the TCP stream reads back, taken from the scene capture's color sink.
 */
class FUnrealCanvasViewportSharedOutput : public TSharedFromThis<FUnrealCanvasViewportSharedOutput, ESPMode::ThreadSafe>
{
public:
	FUnrealCanvasViewportSharedOutput();
	~FUnrealCanvasViewportSharedOutput();

	/** Whether this process can share textures at all (FUnrealCanvasSharedTextureOutput::IsSupported). Where it cannot, the
	 *  stream shares nothing, the punch offers no live kind, and the page keeps its own frames. */
	static bool IsSupported()
	{
		return FUnrealCanvasSharedTextureOutput::IsSupported();
	}

	/** The SharedMemoryMedia unique name this editor publishes under: the same for every stream it runs, and no other
	 *  process's, even one given this process's id later. */
	static FString GetDefaultUniqueName();

	/** Starts publishing under InUniqueName. The capture itself starts with the first frame, at its size. Already
	 *  publishing under that name, it carries on. */
	void Start(const FString& InUniqueName);

	/** Stops publishing. Receivers see the sender close and keep waiting for it. */
	void Stop();

	/** Game thread, every tick: starts the capture again when the frame size changed. */
	void Tick()
	{
		Output.Tick();
	}

	bool IsStarted() const
	{
		return Output.IsStarted();
	}

	const FString& GetUniqueName() const
	{
		return Output.GetUniqueName();
	}

private:
	/** Created with this object and kept for the process, so the render thread can use it without a lock. Stop clears
	 *  the sink before it stops the output. */
	FUnrealCanvasSharedTextureOutput Output;
};
