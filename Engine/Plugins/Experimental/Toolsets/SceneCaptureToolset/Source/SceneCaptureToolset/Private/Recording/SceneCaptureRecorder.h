// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "MediaToolsetVideo/MediaRequest.h"
#include "Misc/Optional.h"
#include "Recording/RecordingFrameSource.h"
#include "SceneCaptureRecordingTypes.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UToolCallAsyncResultSceneCaptureRecording;
class UWorld;
struct FDateTime;

namespace UE::MediaToolsetVideo
{
	enum class EVideoRecordingState : uint8;
}

namespace UE::SceneCaptureToolset::Recording
{
	class FViewportRecordingRequest;

	/** Viewport_<yyyyMMdd-HHmmss>_<RecordingId>.mp4; the GUID keeps editors recording into one project apart. */
	FString MakeRecordingFileName(const FDateTime& Time, const FGuid& RecordingId);

	/** What the recorder reaches outside itself for, so tests can stand in for each. */
	struct FRecorderHooks
	{
		/** Defaults to FPlatformTime::Seconds. */
		TFunction<double()> Now;
		/** Defaults to FPlatformMisc::GetDiskTotalAndFreeSpace. Unset means unknown, which never stops a recording. */
		TFunction<TOptional<uint64>(const FString& Directory)> FreeDiskBytes;
		/** Defaults to CreateViewportFrameSource. */
		TFunction<TUniquePtr<IRecordingFrameSource>(const FSceneCaptureRecordingOptions&, FIntPoint&, FString&)> CreateSource;
		/** Defaults to the ListWorlds entry for a GameViewport recording's World. */
		TFunction<TOptional<FSceneCaptureWorldInfo>(const UWorld*)> FindWorldInfo;
		/** Defaults to <ProjectSaved>/Recordings, made absolute. */
		FString RecordingsDirectory;
		/** Whether the recording indicator is shown. */
		bool bShowIndicator = true;
	};

	/** Runs this module's one active viewport recording and remembers the session's finished ones. Game thread only. */
	class FSceneCaptureRecorder
	{
	public:
		static FSceneCaptureRecorder& Get();

		/** StartupModule: initializes the module's FMediaRequestTracker. */
		void Initialize();
		/** ShutdownModule: shuts the tracker down, which finalizes the active recording or, past its timeout, discards it. */
		void Shutdown();

		/** Validates and starts. Returns false with OutError (a complete, agent-facing sentence) on failure. */
		bool Start(const FSceneCaptureRecordingOptions& Options, TOptional<double> RequestedDurationSeconds, FSceneCaptureRecordingStatus& OutStatus, FString& OutError);
		/** Completes Result now (stored outcome or error) or when the recording settles. */
		void Stop(const FGuid& RecordingId, UToolCallAsyncResultSceneCaptureRecording* Result);
		/** Start with RequestedDurationSeconds, then wait on Result. */
		void Record(const FSceneCaptureRecordingOptions& Options, float DurationSeconds, UToolCallAsyncResultSceneCaptureRecording* Result);
		TArray<FSceneCaptureRecordingStatus> List() const;

		/** The human's controls. No-ops when nothing is active. */
		void StopFromUser();
		void CancelFromUser();

		/** The active recording's progress, for the indicator; unset when idle. */
		TOptional<FSceneCaptureRecordingStatus> GetActiveStatus() const;

		/** The hooks the next Start will use. */
		FRecorderHooks GetHooks() const;

#if WITH_DEV_AUTOMATION_TESTS
		/** Unset restores the defaults. */
		void SetHooksForTesting(TOptional<FRecorderHooks> Hooks);
		/** Discards any active recording, joins it and forgets stored results; ids keep counting. */
		void ResetForTesting();
		/** Runs one tick of the active recording synchronously, so tests need not wait on FTSTicker. */
		void TickForTesting();
		/** Runs what FCoreDelegates::OnEnginePreExit runs, without broadcasting the engine-wide delegate. */
		void HandleEnginePreExitForTesting();
		/** Whether the recorder's entry is in GEditor's ShouldDisableCPUThrottlingDelegates. False outside the editor. */
		bool IsCPUThrottlingOptOutRegisteredForTesting() const;
		/** The active recording's encoder state, or unset when idle. */
		TOptional<UE::MediaToolsetVideo::EVideoRecordingState> GetActiveEncoderStateForTesting() const;
#endif

	private:
		friend class FViewportRecordingRequest;

		/** A recording that has settled, kept for the rest of the session. */
		struct FFinishedRecording
		{
			/** Result's world pointer is cleared; WorldObject supplies it on read for Game worlds and never for PIE ones. */
			FSceneCaptureRecordingStatus Status;
			TWeakObjectPtr<UWorld> WorldObject;
		};

		FSceneCaptureRecorder();

		/** Stops the active recording's capture while rendering is still alive; the encoder finishes at shutdown. */
		void HandleEnginePreExit();

		/** Called by the active request once, as it settles. */
		void OnRecordingSettled(const FViewportRecordingRequest& Request, FFinishedRecording&& Finished);

		/**
		 * A backgrounded editor with "Use less CPU when in background" throttles to a few frames a second and forces
		 * every editor viewport non-realtime, so a recording opts out for as long as it is capturing or finalizing.
		 * Both are no-ops outside the editor, and removing is a no-op when nothing was added.
		 */
		void AddCPUThrottlingOptOut();
		void RemoveCPUThrottlingOptOut();

		/** Completes Result from a stored outcome. */
		static void CompleteFromFinished(const FFinishedRecording& Finished, UToolCallAsyncResultSceneCaptureRecording* Result);
		static FSceneCaptureRecordingStatus ResolveStatus(const FFinishedRecording& Finished);

		UE::MediaToolsetVideo::FMediaRequestTracker Tracker;
		TOptional<FRecorderHooks> HooksOverride;
		TSharedPtr<FViewportRecordingRequest> ActiveRequest;
		TArray<FFinishedRecording> FinishedRecordings;
		FDelegateHandle EnginePreExitHandle;
		/** Identifies the recorder's entry in GEditor's ShouldDisableCPUThrottlingDelegates while it is registered. */
		FDelegateHandle CPUThrottlingOptOutHandle;
	};
}
