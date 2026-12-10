// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/IntPoint.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>

class FRDGBuilder;
class FRDGTexture;
class UMediaCapture;
class USharedMemoryMediaOutput;

/**
 * Publishes frames as SharedMemoryMedia textures under one unique name, so another Unreal process on the same machine
 * (UnrealCanvasApp, a second editor) draws them with a GPU copy instead of a readback. The capture starts at the size
 * of the first frame it is given, and again whenever the frames change size, under new texture names that receivers
 * pick up on their own. The viewport stream publishes through one (FUnrealCanvasViewportSharedOutput), and each window
 * share a client wants drawn natively through its own (UnrealCanvasWindowShare.cpp).
 *
 * The output and capture objects are created at the first Start and kept until this object goes, so a Stop and Start
 * under another name reuses them: a capture that is let go keeps its GPU resources until garbage collection.
 */
class FUnrealCanvasSharedTextureOutput
{
public:
	/** Out of line: the capture types are only declared here. */
	FUnrealCanvasSharedTextureOutput();
	~FUnrealCanvasSharedTextureOutput();

	/**
	 * Whether SharedMemoryMedia shares textures under this process's RHI. Its platforms are D3D12, Vulkan and Metal, and
	 * it keeps their registry private, so the list is mirrored here. Elsewhere nothing is published and the punch offers
	 * no live kind. Always false where UnrealCanvasBridge builds without SharedMemoryMedia
	 * (WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA, UnrealCanvasBridge.Build.cs).
	 */
	static bool IsSupported();

	/** "<Kind>.<process id>.<salt>", the salt drawn once per process: a process id alone can name frames an exited
	 *  editor published, once a new process is given that id. */
	static FString MakeProcessUniqueName(const TCHAR* Kind);

	/** Starts publishing under InUniqueName. The capture itself starts with the first frame, at its size. Already
	 *  publishing under that name, it carries on. Game thread. */
	void Start(const FString& InUniqueName);

	/** Stops publishing. Frames the render thread is given after this are dropped; receivers see the sender close and
	 *  keep waiting for it. Flushes rendering. Game thread. */
	void Stop();

	/** Game thread, every tick while started: starts the capture again when the frame size changed or it failed. */
	void Tick();

	bool IsStarted() const
	{
		return bStarted;
	}

	const FString& GetUniqueName() const
	{
		return UniqueName;
	}

	/** Started, and the capture has not failed at the latest frame size: receivers may be given the name. */
	bool IsPublishing() const;

	/**
	 * Render thread. Publishes Texture, which holds display-encoded color in a texture not marked sRGB, in an 8-bit
	 * format. Frames are dropped until the capture runs at their size, and beyond one per engine frame, since an
	 * immediate capture takes one frame per GFrameCounter. True when the frame went to the capture.
	 */
	bool Publish_RenderThread(FRDGBuilder& GraphBuilder, FRDGTexture* Texture);

	/** Render thread: whether the capture waits for a frame, to learn the size or because it started and has had none
	 *  since. A source that draws only when something changed gives it one anyway. */
	bool WantsFrame_RenderThread() const;

	/** The name and what the capture is doing, for a log line. Game thread. */
	FString Describe() const;

private:
	FString UniqueName;
	bool bStarted = false;

#if WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA
	TStrongObjectPtr<USharedMemoryMediaOutput> Output;
	TStrongObjectPtr<UMediaCapture> Capture;

	/** Size the capture was started for, zero while none runs. Set on the game thread once the capture is running. */
	std::atomic<FIntPoint> CaptureSize{FIntPoint::ZeroValue};

	/** Size of the latest frame given to Publish_RenderThread. */
	std::atomic<FIntPoint> FrameSize{FIntPoint::ZeroValue};

	/** Counts the captures started; the render thread compares it with the one it last published into. */
	std::atomic<uint32> CaptureGeneration{0};

	// Render thread only.
	uint32 PublishedGeneration = 0;
	uint64 LastPublishedFrame = ~uint64(0);

	/** A capture that failed, to start or later, is retried at the same size only after a pause. */
	FIntPoint FailedSize = FIntPoint::ZeroValue;
	double FailedAt = 0.0;
#endif
};
