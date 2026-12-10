// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/FrameRate.h"
#include "Misc/Optional.h"
#include "Misc/Timespan.h"
#include "RenderGraphFwd.h"
#include "RHIFwd.h"
#include "Templates/Atomic.h"
#include "Templates/SharedPointer.h"
#include "TmvMediaFrameInfo.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeMemoryBudget.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FTextureResource;
class IMediaTextureSample;
class UMediaTexture;
struct FImage;
class UTmvMediaTranscodeJob;
struct FRHITextureDesc;
struct FTmvMediaFrameMips;
struct FTmvMediaFrameTimeInfo;
struct FTmvMediaTranscodeJobTime;

namespace UE::TmvMedia
{
	struct FFrameReadbackRequest;

	/**
	 * Budgets one in-flight readback frame, applying the readback stage's own peak-footprint scale to
	 * the measured staging size. Queries live memory stats, so the result reflects conditions now.
	 */
	FFrameMemoryBudget ComputeReadbackFrameBudget(uint64 InStagingBytesPerFrame);
}

/**
 * Render thread object for the media player frame producer.
 * Handles the render thread callbacks and holds the rhi resources.
 */
class FTmvMediaPlayerFrameProducerResource : public TSharedFromThis<FTmvMediaPlayerFrameProducerResource>
{
public:
	/** Readbacks that can be pending at once. A frame rendered while this many are pending is not read back. */
	static constexpr int32 MaxPendingReadbacks = 32;

	FTmvMediaPlayerFrameProducerResource(UTmvMediaTranscodeJob* InParentJob, UMediaTexture* InMediaTexture);

	~FTmvMediaPlayerFrameProducerResource();

	/**
	 * Initializes the dynamic RHI resource on the render thread.
	 */
	void InitRHI(FRHICommandListImmediate& InRHICmdList);

	/**
	 * Releases the dynamic RHI resource on the render thread.
	 */
	void ReleaseRHI();

	/**
	 * Poll all pending readback requests and process the ones that are ready.
	 */
	void ProcessPendingReadbackRequests(FRHICommandListImmediate& InRHICmdList, const FTmvMediaTranscodeJobTime& InTime);

	/**
	 * Captures what the media texture currently shows as the frame at InSampleTime, for a sample the player delivered
	 * but the media texture did not render (a sample without pixels, which leaves the previous frame in place).
	 * Does nothing if a frame at or after InSampleTime was rendered, or if none was rendered yet.
	 */
	void CaptureHeldFrame_RenderThread(const FTimespan& InSampleTime, const FTimespan& InSampleDuration);

	/**
	 * Returns the last sample time that was rendered by the media texture.
	 */
	FTimespan GetLastRenderedSampleTime() const
	{
		return LastRenderedSampleTime;
	}

	/**
	 * Returns the last sample duration that was rendered by the media texture.
	 */
	FTimespan GetLastRenderedSampleDuration() const
	{
		return LastRenderedSampleDuration;
	}

	/**
	 * Returns the number of concurrent samples that are being processed (submitted to transcoding pipeline).
	 */
	int32 GetSubmittedCount() const
	{
		// Acquire: once it reads zero, the work of the frames is done and visible to the caller.
		return SubmittedCount.load(std::memory_order_acquire);
	}

	/**
	 * Returns the number of submitted frames the GPU has returned, which are being converted and encoded on worker threads.
	 */
	int32 GetProcessingCount() const
	{
		return ProcessingCount.load(std::memory_order_relaxed);
	}

	/** Drops the frames still waiting for their readback, for a job that stops before reading them. */
	void CancelPendingReadbacks_RenderThread();

	/**
	 * Set the media frame rate to use to compute the frame indices, and the frame rate the frames are output at.
	 */
	void SetMediaFrameRate_RenderThread(const FFrameRate& InFrameRate, const FFrameRate& InOutputFrameRate)
	{
		MediaFrameRate_RenderThread = InFrameRate;
		OutputFrameRate_RenderThread = InOutputFrameRate;
	}

	/**
	 * Set how long the output lasts, which bounds the frame count when the output frame rate differs from the
	 * source's: the last source frame fills the output up to its end.
	 */
	void SetOutputDuration_RenderThread(const FTimespan& InDuration)
	{
		OutputDuration_RenderThread = InDuration;
	}

	/**
	 * Returns the size in bytes of one in-flight frame's readback staging (all mips), as measured from
	 * the most recently rendered frame. 0 until the first frame has rendered.
	 *
	 * This is the raw staging size, not a per-pool cost: ComputeReadbackFrameBudget charges it
	 * unscaled to the GPU-shared pool and scaled to the physical one.
	 */
	uint64 GetEstimatedFrameStagingBytes() const
	{
		return EstimatedFrameStagingBytes.load(std::memory_order_relaxed);
	}

	/**
	 * Retrieves the budget the render thread actually refused on, so the failure is reported with the
	 * figures that made the decision. Re-measuring on the game thread instead would take a fresh
	 * reading a moment later and print a second, different set of numbers for the same refusal.
	 *
	 * @return false if no frame has been refused, leaving OutBudget untouched.
	 */
	bool TryGetRefusedFrameBudget(UE::TmvMedia::FFrameMemoryBudget& OutBudget) const
	{
		// Acquire pairs with the release store made after RefusedFrameBudget is written, so the budget
		// is guaranteed visible to this thread once the flag reads true.
		if (!bInsufficientMemoryForFrame.load(std::memory_order_acquire))
		{
			return false;
		}

		OutBudget = RefusedFrameBudget;
		return true;
	}

	/** Sets the media texture a video overlay plays into. Game thread, before the first frame renders. */
	void SetOverlayMediaTexture(UMediaTexture* InOverlayMediaTexture);

	/** Uploads a still overlay. */
	void SetOverlayImage_RenderThread(FRHICommandListImmediate& InRHICmdList, const FImage& InImage);

	/** Shows or hides the overlay on the frames captured after this: a video overlay can disappear at its end. */
	void SetOverlayVisible_RenderThread(bool bInVisible)
	{
		bOverlayVisible_RenderThread = bInVisible;
	}

private:
	/** Returns the texture resource from the associated media texture. */
	const FTextureResource* GetMediaTextureResource() const;

	/** Draws the overlay over the transformed frame. Returns the merged frame, or InFrame when there is nothing to draw. */
	FRDGTextureRef AddOverlayPasses(FRDGBuilder& InGraphBuilder, FRDGTextureRef InFrame);

	/** Create the intermediate conversion render target. */
	void CreateRenderTarget_RenderThread(FRHICommandListImmediate& InRHICmdList, const FRHITextureDesc& InRenderTargetDesc);

	/** Callback for the media texture rendering delegate. */
	void OnMediaTextureRendered_RenderThread(const FTextureResource* InMediaTextureResource, TSharedPtr<IMediaTextureSample, ESPMode::ThreadSafe> InMediaTextureSample);

	/** Converts and reads back the media texture's current content as the frame at InSampleTime. */
	void CaptureMediaTexture_RenderThread(const FTextureResource* InMediaTextureResource, const FTimespan& InSampleTime, const FTimespan& InSampleDuration);

	/** Process the given readback request and dispatch the mips to the next transcoding stage. */
	void ProcessAndDispatch(TSharedPtr<UE::TmvMedia::FFrameReadbackRequest>&& InReadbackRequest);

	/** Sends the frame to the converter as InNumOutputFrames consecutive output frames. */
	void DispatchOutputFrames(UTmvMediaTranscodeJob* InParentJob, TUniquePtr<FTmvMediaFrameMips>&& InFrameMips, int32 InNumOutputFrames);

	/** Acquire a readback request from the pool if possible, or create a new one otherwise. */
	TSharedPtr<UE::TmvMedia::FFrameReadbackRequest> AcquireReadbackRequest();

	/** Returns the request to the pool for recycling. */
	void ReleaseReadbackRequest(TSharedPtr<UE::TmvMedia::FFrameReadbackRequest>&& InReadbackRequest);

private:
	/** Pointer to parent job used in render thread. */
	TWeakObjectPtr<UTmvMediaTranscodeJob> ParentJob_RenderThread;

	/** Pointer to the parent media texture used in render thread. */
	TWeakObjectPtr<UMediaTexture> MediaTexture_RenderThread;

	/** Intermediate render target to convert the media texture to desired format for conversion. */
	FTextureRHIRef RenderTargetRhi;
	
	/** Media Frame rate from the player. Used to compute frame index. */
	FFrameRate MediaFrameRate_RenderThread;

	/** Frame rate the frames are output at (the job's override, else the media frame rate). */
	FFrameRate OutputFrameRate_RenderThread;

	/** Keep track of the first rendered sample time to compute the frame index. */
	FTimespan FirstRenderedSampleTime;

	/**
	 * With an output frame rate, the first output frame not yet produced. Each sample's output frames start here, so
	 * they stay contiguous even where rounding at a boundary disagrees with the previous sample's end: a skipped index
	 * would leave the ordered muxer waiting for it forever.
	 */
	int32 NextOutputFrame = 0;

	/** Output frame index of the last frame queued for readback, INDEX_NONE before the first. Render thread only. */
	int32 LastQueuedFrameIndex = INDEX_NONE;

	/** Frames skipped because they rounded to the same output frame as the one before. Render thread only. */
	int32 NumFramesSharingAnIndex = 0;

	/** This is updated on the render thread to keep track of the rendered "play head". */
	std::atomic<FTimespan> LastRenderedSampleTime;

	/** This is updated on the render thread as additional information for controller the player. */
	std::atomic<FTimespan> LastRenderedSampleDuration;

	/** Number of frames submitted to the converter/decoder (in flight after the producer). */
	std::atomic_int32_t SubmittedCount = 0;

	/** Number of the submitted frames that have been read back and are in the converter or encoder. */
	std::atomic_int32_t ProcessingCount = 0;

	/**
	 * Size in bytes of one in-flight frame's readback staging, all mips. Written on the render thread
	 * from the readback texture desc and read on the game thread to size the producer's concurrency
	 * ceiling. 0 until the first frame has rendered.
	 *
	 * Republished on every rendered frame rather than latched at the first, so a resolution or format
	 * change is picked up; a steady-state job just rewrites the same value. Readback heaps are D3D12
	 * system/shared memory, so this figure is charged unscaled to the GPU-shared pool and scaled by
	 * MediaPlayer.HostBytesPerFrameScale for the physical pool - see ComputeReadbackFrameBudget.
	 */
	std::atomic<uint64> EstimatedFrameStagingBytes = 0;

	/**
	 * Set on the render thread when one frame's cost exceeds the budgeted share of a pool it draws on -
	 * physical or GPU-shared, whichever failed. RefusedFrameBudget records which.
	 */
	std::atomic<bool> bInsufficientMemoryForFrame = false;

	/**
	 * The budget as evaluated at the moment of refusal. Written on the render thread before
	 * bInsufficientMemoryForFrame is set and read on the game thread only after observing that flag, so
	 * the release/acquire pair on the flag publishes it safely without needing to be atomic itself.
	 */
	UE::TmvMedia::FFrameMemoryBudget RefusedFrameBudget;

	/** 
	 * Array of pending readback requests. Those are requests that have been submitted to the
	 * gpu and are being polled (on the render thread) until they become "ready", i.e. the gpu
	 * has done the work and it is ready to be processed, i.e. locked-copied-unlocked without 
	 * causing a cpu-gpu stall. 
	 */
	TArray<TSharedPtr<UE::TmvMedia::FFrameReadbackRequest>> PendingRequests;

	/** Set once the pending readbacks are cancelled: no frame is captured after that. */
	bool bReadbacksCancelled_RenderThread = false;

	/** Critical Section for accessing the AvailableRequests. */
	FCriticalSection AvailableRequestsLock;

	/** Array of free available requests (for reuse). */
	TArray<TSharedPtr<UE::TmvMedia::FFrameReadbackRequest>> AvailableRequests;

	/** Information about the desired mip formats for the encoder. */
	TArray<FTmvMediaFrameMipInfo> TargetMipInfo;

	/** Copy of the job's transform, if it has one. Job settings don't change once the job runs. */
	TOptional<FTmvMediaTranscodeTransform> Transform;

	/** Copy of the job's overlay, if it has one (it comes with a transform). */
	TOptional<FTmvMediaTranscodeOverlay> Overlay;

	/** A video overlay's media texture, which its own player renders ahead of each frame. */
	TWeakObjectPtr<UMediaTexture> OverlayMediaTexture_RenderThread;

	/** A still overlay, uploaded once. */
	FTextureRHIRef OverlayImageRhi;

	/** Whether the overlay shows on the frames captured from now on. */
	bool bOverlayVisible_RenderThread = true;

	/** Whether an overlay that cannot be drawn was reported already. */
	bool bOverlayErrorReported = false;

	/** Copy of the job's output frame rate, if it overrides the source's. */
	TOptional<FFrameRate> OutputFrameRate;

	/** Whether the job encodes mips, which a transformed frame then has to regenerate. */
	bool bEnableMipMapping = false;

	/** Whether the job reads a trim window, past which rendered frames are dropped. */
	bool bTrimmed = false;

	/** Length of the output, see SetOutputDuration_RenderThread. Zero until the producer knows it. */
	FTimespan OutputDuration_RenderThread;
};
