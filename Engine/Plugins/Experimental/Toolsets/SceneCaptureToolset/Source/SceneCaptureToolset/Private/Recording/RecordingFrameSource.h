// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

class SWidget;
struct FSceneCaptureRecordingOptions;

namespace UE::SceneCaptureToolset::Recording
{
	struct FRecordedFrame
	{
		/** GetOutputSize() pixels, top-down BGRA8. */
		TArray<FColor> Pixels;
		double TimeSeconds = 0.0;
	};

#if WITH_DEV_AUTOMATION_TESTS
	/** What a viewport frame source did, for tests to bound. */
	struct FFrameSourceTestCounters
	{
		/** Times capture was set up against the viewport, the first time included. */
		int32 GrabberBuilds = 0;
		/** Frames actually asked of the viewport, as opposed to RequestFrame calls, which a hidden viewport ignores. */
		int32 CaptureRequests = 0;
		/** RequestFrame calls that asked for nothing because no window presented the viewport. */
		int32 HiddenSkips = 0;
	};
#endif

	/** Where a recording's frames come from. Created at Start and destroyed when the recording settles. */
	class IRecordingFrameSource
	{
	public:
		virtual ~IRecordingFrameSource() = default;

		/** Output frame size, fixed for the recording's life. */
		virtual FIntPoint GetOutputSize() const = 0;

		/**
		 * False once the viewport itself is gone: its widget or editor viewport destroyed, or its world torn down.
		 * A viewport that is only hidden, in no window or a minimized one, is still alive. Game thread.
		 */
		virtual bool IsAlive() const = 0;

		/** Asks for the next presented frame, stamped TimeSeconds. Game thread. */
		virtual void RequestFrame(double TimeSeconds) = 0;

		/** Appends frames completed since the last call, oldest first. Game thread. */
		virtual void CollectFrames(TArray<FRecordedFrame>& OutFrames) = 0;

		/** Appends warnings raised since the last call. Game thread. */
		virtual void CollectWarnings(TArray<FString>& OutWarnings) = 0;

		/** Stops capture after collecting outstanding frames into OutFrames. Idempotent. Game thread. */
		virtual void Stop(TArray<FRecordedFrame>& OutFrames) = 0;

		/** Adds Widget over the recorded viewport, or does nothing if the host is gone. */
		virtual void AttachOverlay(const TSharedRef<SWidget>& Widget) = 0;
		virtual void DetachOverlay(const TSharedRef<SWidget>& Widget) = 0;

		/** The recorded viewport's top-right corner in desktop space, for placing the control window. */
		virtual TOptional<FVector2D> GetViewportTopRightOnScreen() const = 0;

		/** What is recorded, for the agent to confirm: an editor viewport's DisplayName, or the game viewport's world. */
		virtual FString GetViewportName() const
		{
			return FString();
		}

#if WITH_DEV_AUTOMATION_TESTS
		virtual FFrameSourceTestCounters GetCountersForTesting() const
		{
			return {};
		}
#endif
	};

	/**
	 * The output size for a viewport of ViewportSize: aspect kept, never upscaled, longest edge at most
	 * MaxResolution and CVarMax, fitted inside the H.264 encoder's 4096x2304 maximum, each edge rounded down to
	 * even. Warns when CVarMax overrides MaxResolution and when the encoder maximum clamps the size.
	 * The result can be under 2x2; callers reject that.
	 */
	FIntPoint ComputeRecordingOutputSize(FIntPoint ViewportSize, int32 MaxResolution, int32 CVarMax, TArray<FString>& OutWarnings);

	/**
	 * Resolves Options to a live viewport and builds a grabber at OutputSize. Null with OutError on failure.
	 * Validates the source, world and ViewportId; Options' numeric fields must already be valid. Game thread.
	 */
	[[nodiscard]] TUniquePtr<IRecordingFrameSource> CreateViewportFrameSource(const FSceneCaptureRecordingOptions& Options, FIntPoint& OutOutputSize, FString& OutError);
}
