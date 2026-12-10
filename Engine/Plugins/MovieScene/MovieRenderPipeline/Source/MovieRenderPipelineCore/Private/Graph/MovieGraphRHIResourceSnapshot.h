// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

class UMovieGraphEvaluatedConfig;
class UMovieGraphPipeline;
struct FMovieGraphTimeStepData;

namespace UE::RHIResourceSnapshot
{
	struct FMetadata;
}

namespace UE::MovieGraph::Private
{
	class FMovieGraphRHIResourceSnapshotterState;

	/** Owns callback state used to trigger best-effort RHI resource snapshots. */
	class FMovieGraphRHIResourceSnapshotter final
	{
	public:
		/** Registers lifetime-safe RHI resource snapshot callbacks. */
		FMovieGraphRHIResourceSnapshotter();

		/** Disables callback handling before releasing owned state. */
		~FMovieGraphRHIResourceSnapshotter();

		/** Snapshotter ownership is unique because construction registers delegate callbacks. */
		FMovieGraphRHIResourceSnapshotter(const FMovieGraphRHIResourceSnapshotter&) = delete;
		FMovieGraphRHIResourceSnapshotter& operator=(const FMovieGraphRHIResourceSnapshotter&) = delete;

		/** Enables or disables snapshot callback handling. */
		void SetEnabled(const bool bInEnabled);

		/** Updates the output path and metadata used by the next callback-triggered snapshot. */
		void Update(const FString& InFilename, UE::RHIResourceSnapshot::FMetadata&& InMetadata);

	private:
		/** Shared callback state kept alive safely by delegate bindings. */
		TSharedRef<FMovieGraphRHIResourceSnapshotterState, ESPMode::ThreadSafe> State;
	};

	/** Enables or disables callback handling if the snapshotter exists, creating one only when enabling is requested. */
	void SetRHIResourceSnapshotterEnabled(TUniquePtr<FMovieGraphRHIResourceSnapshotter>& RHIResourceSnapshotter, const bool bInEnabled);

#if !UE_BUILD_SHIPPING
	/** Captures the per-frame decisions needed to write an explicit RHI resource snapshot after rendering. */
	struct FMovieGraphRHIResourceSnapshotFrameState
	{
		/** Destination path for an explicit per-frame snapshot. */
		FString SnapshotPath;

		/** Human-readable capture name to store in snapshot metadata. */
		FString CaptureName;

		/** Movie render output frame number to store in snapshot metadata. */
		int32 OutputFrameNumber = 0;

		/** Whether an explicit per-frame snapshot should be written after rendering. */
		bool bWriteSnapshot = false;
	};

	/** Updates callback-triggered snapshot state and returns any explicit per-frame snapshot work requested for this frame. */
	FMovieGraphRHIResourceSnapshotFrameState PrepareRHIResourceSnapshotForFrame(UMovieGraphPipeline* Pipeline, const FMovieGraphTimeStepData& TimeStepData, TUniquePtr<FMovieGraphRHIResourceSnapshotter>& RHIResourceSnapshotter);

	/** Enqueues a render command that captures tracked RHI resources after the frame's rendering commands, then records the successful path. */
	void WriteRHIResourceSnapshotForFrame(const FMovieGraphRHIResourceSnapshotFrameState& FrameState, const TSharedRef<FString, ESPMode::ThreadSafe>& LastRHIResourceSnapshotPath);
#endif	// UE_BUILD_SHIPPING

#if WITH_EDITOR
	/** Returns whether the post-render graph requests opening a successful explicit snapshot in Render Resource Viewer. */
	bool ShouldOpenRHIResourceSnapshotInRenderResourceViewer(const UMovieGraphEvaluatedConfig* PostRenderEvaluatedGraph);

	/** Opens the snapshot file in Render Resource Viewer, logging warnings for missing paths or load failures. */
	void OpenRHIResourceSnapshotInRenderResourceViewer(const FString& SnapshotPath);
#endif	// WITH_EDITOR
}
