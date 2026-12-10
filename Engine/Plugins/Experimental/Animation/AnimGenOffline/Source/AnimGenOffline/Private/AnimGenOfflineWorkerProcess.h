// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineWorkerSubprocess.h"
#include "LearningSharedMemory.h"
#include "LearningTrainer.h"

namespace UE::AnimGenOffline
{
	// Identifies the Python worker that serves inference for a generator, plus the sys.path entries it
	// needs (the generator's Content/Python and its bundled site-packages).
	struct FAnimGenOfflineWorkerLaunchConfig
	{
		FString WorkerScriptPath;
		TArray<FString> ExtraPythonPaths;

		bool IsValid() const
		{
			return !WorkerScriptPath.IsEmpty();
		}
	};

	// Manages a persistent out-of-process Python worker that loads the model once and serves inference
	// requests. Inference runs in a separate process so torch executes on that process's own main
	// thread, which the embedded interpreter's worker threads could not do reliably. Data crosses
	// through GUID named shared memory (the AnimGen pattern) with a small JSON for strings and scalars.
	// Each instance is bound to a single worker script for its lifetime; the pool hands them out.
	class FAnimGenOfflineWorkerProcess
	{
	public:
		enum class EStatus : uint8
		{
			Idle,
			Running,
			Done,
			Error,
			Cancelled,
		};

		// What the worker says about its model. The worker sets it itself where it loads and unloads.
		// NotReported is a live worker whose script never writes the state.
		enum class EModelState : uint8
		{
			NotReported,
			NotLoaded,
			Loading,
			Loaded,
		};

		// Reserved status reported until a newly launched worker starts processing its first request.
		static constexpr int32 InitializingStatusCode = -1;

		// Construction is cheap: it only derives the per-instance sidecar file paths. The subprocess
		// and shared memory come into existence on the first Submit or RunBlocking.
		explicit FAnimGenOfflineWorkerProcess(const FString& InWorkerScriptPath);
		FAnimGenOfflineWorkerProcess() = delete;

		// The per-script directory holding a worker's sidecar files, unique per pooled worker. Workers
		// and their generator plugins exchange extra files here, such as a motion correction file.
		static FString GetExchangeDir(const FString& InWorkerScriptPath);

		// A directory for large derived data a worker rebuilds on demand, shared across pooled workers, such as a
		// text encoder cache. Under Intermediate, so it never reaches source control and deleting it forces a rebuild.
		static FString GetDerivedDataDir(const FString& SubDirName);

		// The number of frames the output buffers hold for one request, summed over its variations. A request
		// with more frames is rejected, and a request reduces its variations until they fit.
		static int32 GetMaxFramesPerRequest();

		~FAnimGenOfflineWorkerProcess();

		// Submit a request without blocking. Launches or relaunches the worker for Config as needed.
		// Returns false if the worker could not launch, the input is too large, or one is already in
		// flight. Poll() then GetStatus() to observe completion.
		bool Submit(const FAnimGenOfflineWorkerLaunchConfig& Config, const FAnimGenOfflineInferenceInput& Input);

		// Pump the subprocess output and liveness. Call once per frame on the game thread.
		void Poll();

		EStatus GetStatus() const;
		float GetProgress() const;

		// Whether the worker subprocess is launched and still alive. False before the first job and after a shutdown.
		bool IsRunning() const;

		// The Python worker script this instance runs.
		const FString& GetWorkerScriptPath() const;

		// Returns InitializingStatusCode while a cold worker starts, otherwise the status code last
		// reported by the generator. Zero means no special phase is running.
		int32 GetStatusCode() const;

		// Optional free form detail for the current status code, for example a downloaded byte count.
		// Written by the worker as UTF-8 into its own shared memory block; empty when unused.
		FText GetStatusDetailText() const;

		// The GPU memory this worker's torch allocator has actively allocated, in bytes. Zero while the
		// worker is not running or has not loaded a model onto the device yet. Excludes the process's
		// CUDA context and the allocator's free pool, so it reads lower than the driver's per-process figure.
		uint64 GetGpuMemoryUsedBytes() const;

		// The model state the worker published. NotLoaded while the process is not alive, since a model only lives
		// inside it. OutDetailFlags receives the generator defined bits of a loaded model, zero in every other state.
		EModelState GetModelState(int32* OutDetailFlags = nullptr) const;

		// Read the finished result into Output. Valid when GetStatus() == Done. Returns false on failure.
		bool ReadOutput(FAnimGenOfflineInferenceOutput& Output);

		// Submits a request that generates nothing, such as a model load the worker script understands. The caller waits for it
		// and calls FinishControlRequest, or calls DetachControlRequest so Poll acknowledges it once it ends.
		bool SubmitControlRequest(const FAnimGenOfflineWorkerLaunchConfig& Config, const FAnimGenOfflineInferenceInput& Input);

		// Whether a control request was submitted and is not finished or acknowledged yet. No generation may start meanwhile.
		bool IsRunningControlRequest() const;

		// Reads the result code and error message a finished control request wrote. Returns false when it wrote none.
		bool ReadControlResult(int32& OutResultCode, FString& OutErrorMessage) const;

		// Acknowledges a finished control request that its caller waited for.
		void FinishControlRequest();

		// Leaves a control request that still runs to Poll, which acknowledges it once it ends.
		void DetachControlRequest();

		// Return the controller to Idle after the caller has consumed a Done, Error or Cancelled result.
		void Acknowledge();

		// Request cancellation of the in-flight job. The worker aborts at its next progress poll.
		void Cancel();

		// Submits and blocks until the worker finishes, for synchronous and batch generation. False on a launch failure or a worker error.
		// ServiceCallback runs each poll so the caller can service worker requests that need the editor process.
		bool RunBlocking(const FAnimGenOfflineWorkerLaunchConfig& Config,
		                 const FAnimGenOfflineInferenceInput& Input,
		                 FAnimGenOfflineInferenceOutput& Output,
		                 const TFunction<void()>& ServiceCallback = TFunction<void()>());

		// Signal the worker to exit, terminate it, and free shared memory. Safe to call more than once. A worker the
		// OS has not reaped within the wait keeps exiting unattended: Poll reaps it, and a relaunch joins it first.
		void Shutdown();

		// Whether the worker was shut down and its process is still exiting. Such a worker holds no model for the editor any more.
		bool IsExiting() const;

#if WITH_DEV_AUTOMATION_TESTS
		// Makes the next Shutdown treat the worker as not reaped within its wait, which a test cannot provoke on
		// demand. That shutdown asks the worker to exit but does not terminate it.
		void SimulateSlowExitForTest();
		bool IsExitPendingForTest() const;
#endif

	private:
		bool EnsureLaunched(const FAnimGenOfflineWorkerLaunchConfig& Config);

		// Acknowledges a detached control request that ended and logs its failure, which nobody else reads.
		void FinishDetachedControlRequest();
		bool AllocateSharedMemory();
		void FreeSharedMemory();

		// Serialize Input to the request JSON sidecar file. NumVariations is the buffer-clamped variation
		// count Submit resolved, overriding Input's raw value. Returns false when the file could not be
		// written, in which case no request must be published to the worker.
		bool WriteRequest(const FAnimGenOfflineInferenceInput& Input, int32 NumVariations);

		// Optionally signal a clean exit, force terminate, then block up to ReapWaitSeconds until the OS reports the
		// process gone. Returns false when it is still alive after the wait, in which case a relaunch must not proceed.
		bool TerminateAndWait(bool bRequestCleanExit, double ReapWaitSeconds);

		// Clears the pending exit of a worker the OS now reports gone, and logs how long its shutdown took.
		void CompletePendingExit();

		// Marks a stopped worker the OS still reports alive. ShutdownStartTime is when its shutdown began.
		void BeginPendingExit(double ShutdownStartTime);

		// Deletes the request file of the last request, which can hold credentials such as an access token.
		void DeleteRequestFile();

		FAnimGenOfflineWorkerSubprocess Subprocess;
		bool bLaunched = false;

		// True from writing a request file until it is deleted, so polling does not touch the file system every frame.
		bool bRequestFilePending = false;
		bool bInitializing = false;

		// Who acknowledges the control request in flight: its waiting caller, or Poll once the caller stopped waiting.
		enum class EControlRequestState : uint8
		{
			None,
			Awaited,
			Detached,
		};
		EControlRequestState ControlRequestState = EControlRequestState::None;

		// Set by a shutdown whose worker outlived the wait, until the OS reports that worker gone. The
		// worker is terminated and unmapped by then, so it must never be handed another request.
		bool bExitPending = false;
		double ExitPendingStartTime = 0.0;

#if WITH_DEV_AUTOMATION_TESTS
		bool bSimulateSlowExitForTest = false;
#endif
		int32 LastRequestId = 0;

		// Variation and frame counts Submit resolved for the last request, bounding what the worker
		// may report back, so stale shared-memory bytes of an earlier larger request stay unread.
		int32 LastRequestNumVariations = 1;
		int32 LastRequestNumFrames = 0;

		// The Python worker script this instance runs. Fixed for the lifetime of the instance.
		FString WorkerScriptPath;

		// Per-instance file paths derived once from the project intermediate directory, so pooled
		// workers cannot overwrite each other's config, request, or result sidecar files.
		FString ConfigJsonPath;
		FString RequestJsonPath;
		FString ResultJsonPath;

		bool bSharedMemoryAllocated = false;
		Learning::TSharedMemoryArrayView<1, volatile int32> Control;
		Learning::TSharedMemoryArrayView<1, float> TrajectoryPositions;
		Learning::TSharedMemoryArrayView<1, float> TrajectoryOrientations;
		Learning::TSharedMemoryArrayView<1, float> OutputPositions;
		Learning::TSharedMemoryArrayView<1, float> OutputRotations;
		Learning::TSharedMemoryArrayView<1, uint8> OutputContactFlags;

		// Null-terminated UTF-8 status detail the worker publishes next to its status code.
		Learning::TSharedMemoryArrayView<1, uint8> StatusDetail;
	};

	// Owns one persistent worker per Python worker script, so every generator's model stays resident
	// instead of being dropped whenever another generator needs the process. Workers live until module
	// shutdown; generation itself stays serialized by the generation manager, idle workers just stay warm.
	class FAnimGenOfflineWorkerPool
	{
	public:
		// The persistent worker for Config's script, created on first use. Null when Config is invalid.
		// Creation does not launch anything; the worker's first Submit or RunBlocking does.
		FAnimGenOfflineWorkerProcess* FindOrAddWorker(const FAnimGenOfflineWorkerLaunchConfig& Config);

		// The worker for Config's script when the pool has one, else null. Never adds a worker.
		FAnimGenOfflineWorkerProcess* FindWorker(const FAnimGenOfflineWorkerLaunchConfig& Config) const;

		// Pump stdout and liveness of every worker. Idle warm workers must be pumped too, otherwise a
		// full stdout pipe blocks their Python process and crashes go undetected.
		void PollAll();

		// The summed GPU memory held by all live workers, in bytes. Zero when no worker is running or
		// none has loaded a model yet.
		uint64 GetGpuMemoryUsedBytes() const;

		// Whether any worker runs a control request, which holds back the next generation until it ends.
		bool IsAnyWorkerRunningControlRequest() const;

		// Terminate every worker and free its shared memory, dropping any loaded models.
		void ShutdownAll();

		// Calls Visitor for every pooled worker, including shut down ones that relaunch on their next job.
		void ForEachWorker(TFunctionRef<void(const FAnimGenOfflineWorkerProcess& Worker)> Visitor) const;

	private:
		// Keyed by the absolute worker script path. TUniquePtr keeps worker addresses stable across map
		// growth, so callers may hold the raw pointer for the pool's lifetime.
		TMap<FString, TUniquePtr<FAnimGenOfflineWorkerProcess>> WorkersByScriptPath;
	};
}
