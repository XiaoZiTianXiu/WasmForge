// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "HAL/Thread.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "WindowShare/UnrealCanvasWindowShareProtocol.h"

#include <atomic>

class FUnrealCanvasSharedTextureOutput;
class SWindow;
struct FUnrealCanvasWindowFrame;

/**
 * Captures shared windows from the pixels Slate already painted: under -RenderOffscreen every SWindow renders into
 * its own texture and FSlateRenderer::OnBackBufferReadyToPresent still fires for each one. A share's frame is its host
 * window's back buffer with the windows over it (menus, tooltips, drag decorators, modals) composited in by screen
 * position, since Slate makes each of those a window of its own. Copies are read back asynchronously (a ring per
 * window), converted and composited on a worker task; nothing waits on the GPU.
 *
 * A share can also be composited on the GPU, for a SharedMemoryMedia output: each of its windows is copied into a
 * texture of its own as Slate draws it, and once Slate has drawn every window of a tick, CompositeGpu draws them into
 * one picture with the same blend as the CPU composite and hands it to the share's output.
 */
class FUnrealCanvasWindowCapture
{
public:
	/** One window drawn into a share's frame. */
	struct FLayer
	{
		/** Identity only: compared with the window the renderer reports. */
		const SWindow* Window = nullptr;
		/** The window's top left relative to the host's, in pixels. */
		FIntPoint Offset = FIntPoint::ZeroValue;
		float Opacity = 1.0f;
		/** The window and the run of plans it has been in without a gap; its pixels and copies are kept by this. A new
		 *  window can have the address of one that went, and a window shown again (Slate's tooltip window) still has
		 *  pixels from before; each of those gets a new serial. */
		uint64 Serial = 0;
	};

	/** What to capture for one share this frame. Layers run bottom to top; the first is the host. */
	struct FPlan
	{
		uint32 ShareId = 0;
		/** Counts the plans as they are made: a frame of a later plan has the newer layout of the popups and cursor. */
		uint64 Seq = 0;
		TArray<FLayer> Layers;
		uint32 AppliedSeq = 0;
		double AppliedTime = 0.0;
		/** The pointer shape over the share when the plan was made. */
		UE::UnrealCanvasBridge::WindowShare::ECursorShape Cursor = UE::UnrealCanvasBridge::WindowShare::ECursorShape::Default;
		/** False while nobody watches the share: nothing is copied, but its windows' last pixels are kept, since a
		 *  host is not drawn again while a modal is up and a client may reconnect then. */
		bool bActive = true;
		/** Read the host back this tick, for a frame with pixels: some client's pixel rate is due. The popups of an
		 *  active share are read back every tick, so that a host readback composites them as they are now. */
		bool bReadback = true;
		/** Copy the windows on the GPU too and composite them there (CompositeGpu). */
		bool bGpuComposite = false;
		/** Where the GPU composite is published; null while it is not. */
		TSharedPtr<FUnrealCanvasSharedTextureOutput, ESPMode::ThreadSafe> SharedOutput;
		/** Neither composite nor publish: a modal loop or slow task ticks Slate without ending an engine frame, so the
		 *  capture would refuse the frame. */
		bool bPublishPaused = false;
	};

	using FOnFrame = TFunction<void(const TSharedRef<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe>&)>;

	FUnrealCanvasWindowCapture();
	~FUnrealCanvasWindowCapture();

	/** Starts listening to the renderer; OnFrame runs on a worker task for every composited frame. Game thread. */
	void Start(FOnFrame OnFrame);

	/** Stops listening and waits for the render thread. Copies in flight finish and are dropped. Game thread. */
	void Stop();

	bool IsRunning() const
	{
		return BackBufferHandle.IsValid();
	}

	/** Replaces what is captured, from the frame Slate draws next. Game thread, every Slate tick. */
	void SetPlans(TArray<FPlan> Plans);

	/** Composites on the GPU each share whose plan asks for it and whose windows were drawn since its last composite,
	 *  and publishes it. Game thread, once per Slate tick after Slate drew its windows (FSlateApplication::OnPostTick):
	 *  a popup is drawn after its host, so a composite at the host's own callback would be a frame late. */
	void CompositeGpu();

	/** The share's next GPU composite comes back in TakeGpuShots. Its plan must ask for the GPU composite until then.
	 *  Game thread. */
	void RequestGpuShot(uint32 ShareId, const FString& Path);

	struct FGpuShot
	{
		uint32 ShareId = 0;
		FString Path;
		FIntPoint Size = FIntPoint::ZeroValue;
		TArray<FColor> Pixels;
	};

	/** The GPU shots read back since the last call. Game thread. */
	TArray<FGpuShot> TakeGpuShots();

	/** Whether the share has a window the GPU path cannot composite (a float back buffer), so nothing of it should be
	 *  published. Any thread. */
	bool IsGpuCompositeUnsupported(uint32 ShareId) const;

	/** Counters since Start: copies queued (and their render-thread time), conversions and composites (worker time),
	 *  frames skipped because every copy of the window was still in flight, and GPU submits forced for a copy that
	 *  waited (a modal loop ends no frame). Then the GPU path: windows copied into their layer textures, composites
	 *  drawn, and composites the outputs took. */
	struct FStats
	{
		uint64 Copies = 0;
		double CopyMs = 0.0;
		uint64 Conversions = 0;
		double ConvertMs = 0.0;
		uint64 Composites = 0;
		double CompositeMs = 0.0;
		uint64 Skipped = 0;
		uint64 StallSubmits = 0;
		uint64 GpuCopies = 0;
		uint64 GpuComposites = 0;
		uint64 GpuPublishes = 0;
	};
	FStats GetStats() const;

	/** What the last composite with popups did with each of them (found, size, place, opacity, mean alpha). */
	FString GetLastLayerReport() const;

	struct FShared;

private:
	TSharedRef<FShared, ESPMode::ThreadSafe> Shared;
	FDelegateHandle BackBufferHandle;
	/** Asks the render thread every millisecond or two whether a copy has come back, rather than at the next frame
	 *  (a whole editor frame later at 30 fps). */
	FThread PollThread;
	std::atomic<bool> bPollRun{false};
};
