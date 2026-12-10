// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineWorkerProcess.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineLog.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::AnimGenOffline
{
	namespace
	{
		// Control flag indices, shared with the Python workers of the generator plugins. CtrlStatusCode carries a
		// generator-defined phase code, 0 = none. The model slots are optional.
		constexpr int32 CtrlRequestId = 0;
		constexpr int32 CtrlStatus = 1;
		constexpr int32 CtrlProgress = 2;
		constexpr int32 CtrlCancel = 3;
		constexpr int32 CtrlExit = 4;
		constexpr int32 CtrlNumFramesOut = 5;
		constexpr int32 CtrlNumBonesOut = 6;
		constexpr int32 CtrlNumContactOut = 7;
		constexpr int32 CtrlStatusCode = 8;
		constexpr int32 CtrlGpuMemUsedMiB = 9;
		constexpr int32 CtrlNumVariationsOut = 10;
		constexpr int32 CtrlWorkerStarted = 11;
		constexpr int32 CtrlModelState = 12;
		constexpr int32 CtrlModelDetailFlags = 13;
		constexpr int32 CtrlNum = 14;

		// Size of the shared UTF-8 status detail block the worker writes next to its status code.
		constexpr int32 StatusDetailNumBytes = 256;

		// Status values the worker writes into CtrlStatus.
		constexpr int32 StatusIdle = 0;
		constexpr int32 StatusRunning = 1;
		constexpr int32 StatusDone = 2;
		constexpr int32 StatusError = 3;
		constexpr int32 StatusCancelled = 4;

		// Model state values the worker writes into CtrlModelState. Zero is a worker that never reports one.
		constexpr int32 ModelStateNotLoaded = 1;
		constexpr int32 ModelStateLoading = 2;
		constexpr int32 ModelStateLoaded = 3;

		// Upper bounds for the shared output buffers. A request larger than this is rejected.
		constexpr int32 MaxFrames = 4096;
		constexpr int32 MaxBones = 160;
		constexpr int32 MaxContactPoints = 16;

		// Upper bound on variations per request. They pack variation-major, so a request gets min(MaxVariations, MaxFrames / NumFrames).
		// Variation caps of generator plugins and MaxVariationButtons of the section details must change with it.
		constexpr int32 MaxVariations = 8;

		// Wall-clock ceiling for the synchronous spin in RunBlocking. Deliberately generous, because a
		// first run can download and load a multi-gigabyte model before it reports any progress.
		constexpr double BlockingRunTimeoutSeconds = 45.0 * 60.0;

		// How long a shutdown blocks the game thread for the OS to reap the terminated worker. Tearing down
		// a loaded model can take longer, in which case the worker keeps exiting unattended.
		constexpr double ShutdownReapWaitSeconds = 1.0;

		// How long a relaunch waits for the previous worker to be gone, which is generous because the
		// alternative is failing the generation that asked for the launch.
		constexpr double RelaunchReapWaitSeconds = 10.0;

		FString IntermediateDir()
		{
			return FPaths::ProjectIntermediateDir() / TEXT("AnimGenOffline");
		}
	}

	FString FAnimGenOfflineWorkerProcess::GetDerivedDataDir(const FString& SubDirName)
	{
		return IntermediateDir() / SubDirName;
	}

	int32 FAnimGenOfflineWorkerProcess::GetMaxFramesPerRequest()
	{
		return MaxFrames;
	}

	FString FAnimGenOfflineWorkerProcess::GetExchangeDir(const FString& InWorkerScriptPath)
	{
		// Each pooled worker gets its own directory so simultaneous workers cannot overwrite each
		// other's files. The path hash disambiguates two scripts that share a base filename.
		return IntermediateDir() / FString::Printf(TEXT("%s_%08X"),
			*FPaths::GetBaseFilename(InWorkerScriptPath),
			GetTypeHash(FPaths::ConvertRelativePathToFull(InWorkerScriptPath)));
	}

	FAnimGenOfflineWorkerProcess::FAnimGenOfflineWorkerProcess(const FString& InWorkerScriptPath)
		: WorkerScriptPath(InWorkerScriptPath)
	{
		const FString InstanceDir = GetExchangeDir(InWorkerScriptPath);
		ConfigJsonPath = InstanceDir / TEXT("worker_config.json");
		RequestJsonPath = InstanceDir / TEXT("request.json");
		ResultJsonPath = InstanceDir / TEXT("result.json");
	}

	FAnimGenOfflineWorkerProcess::~FAnimGenOfflineWorkerProcess()
	{
		Shutdown();
	}

	bool FAnimGenOfflineWorkerProcess::AllocateSharedMemory()
	{
		Control = Learning::SharedMemory::Allocate<1, volatile int32>({CtrlNum});
		TrajectoryPositions = Learning::SharedMemory::Allocate<1, float>({MaxFrames * 3});
		TrajectoryOrientations = Learning::SharedMemory::Allocate<1, float>({MaxFrames * 4});
		OutputPositions = Learning::SharedMemory::Allocate<1, float>({MaxFrames * MaxBones * 3});
		OutputRotations = Learning::SharedMemory::Allocate<1, float>({MaxFrames * MaxBones * 4});
		OutputContactFlags = Learning::SharedMemory::Allocate<1, uint8>({MaxFrames * MaxContactPoints});
		StatusDetail = Learning::SharedMemory::Allocate<1, uint8>({StatusDetailNumBytes});

		bSharedMemoryAllocated =
			Control.Region != nullptr &&
			TrajectoryPositions.Region != nullptr &&
			TrajectoryOrientations.Region != nullptr &&
			OutputPositions.Region != nullptr &&
			OutputRotations.Region != nullptr &&
			OutputContactFlags.Region != nullptr &&
			StatusDetail.Region != nullptr;

		if (!bSharedMemoryAllocated)
		{
			UE_LOGF(LogAnimGenOffline, Error, "FAnimGenOfflineWorkerProcess - Failed to allocate shared memory.");
			FreeSharedMemory();
		}
		return bSharedMemoryAllocated;
	}

	void FAnimGenOfflineWorkerProcess::FreeSharedMemory()
	{
		Learning::SharedMemory::Deallocate(Control);
		Learning::SharedMemory::Deallocate(TrajectoryPositions);
		Learning::SharedMemory::Deallocate(TrajectoryOrientations);
		Learning::SharedMemory::Deallocate(OutputPositions);
		Learning::SharedMemory::Deallocate(OutputRotations);
		Learning::SharedMemory::Deallocate(OutputContactFlags);
		Learning::SharedMemory::Deallocate(StatusDetail);
		bSharedMemoryAllocated = false;
	}

	bool FAnimGenOfflineWorkerProcess::EnsureLaunched(const FAnimGenOfflineWorkerLaunchConfig& Config)
	{
		// The pool hands out one worker per script, so a mismatch here is a programming error.
		if (!ensureMsgf(Config.WorkerScriptPath == WorkerScriptPath,
			TEXT("FAnimGenOfflineWorkerProcess - Config script '%s' does not match this worker's script '%s'."),
			*Config.WorkerScriptPath, *WorkerScriptPath))
		{
			return false;
		}

		if (bLaunched && !bExitPending && Subprocess.IsRunning())
		{
			return true;
		}

		// Join a dead or dying worker fully before relaunching, keeping shared memory mapped. Without
		// the wait, the subprocess Launch can run while the OS still reports the old process alive.
		if (bLaunched && !TerminateAndWait(/*bRequestCleanExit*/ false, RelaunchReapWaitSeconds))
		{
			UE_LOGF(LogAnimGenOffline, Error,
				"FAnimGenOfflineWorkerProcess - Worker '%ls' did not terminate in time. It cannot be relaunched yet.",
				*WorkerScriptPath);
			return false;
		}

		if (!bSharedMemoryAllocated && !AllocateSharedMemory())
		{
			return false;
		}

		// Reset the control block and the status detail for the new worker.
		for (int32 Index = 0; Index < CtrlNum; ++Index)
		{
			Control.View[Index] = 0;
		}
		FMemory::Memzero(StatusDetail.View.GetData(), StatusDetailNumBytes);
		LastRequestId = 0;

		IFileManager& FileManager = IFileManager::Get();
		FileManager.MakeDirectory(*FPaths::GetPath(ConfigJsonPath), true);

		// A request file an editor crash left behind can still hold credentials, so a new worker starts without it.
		DeleteRequestFile();

		// Write the launch config the worker reads to map shared memory and set up its import paths.
		const TSharedRef<FJsonObject> ConfigObject = MakeShared<FJsonObject>();
		ConfigObject->SetStringField(TEXT("ControlGuid"), Control.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("TrajPosGuid"), TrajectoryPositions.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("TrajOrientGuid"), TrajectoryOrientations.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("OutPosGuid"), OutputPositions.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("OutRotGuid"), OutputRotations.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("OutContactGuid"), OutputContactFlags.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("StatusDetailGuid"), StatusDetail.GetPlatformGuidString());
		ConfigObject->SetNumberField(TEXT("StatusDetailNumBytes"), StatusDetailNumBytes);
		ConfigObject->SetNumberField(TEXT("ControlNum"), CtrlNum);
		// The worker holds an OS handle to this process and exits when it signals. CreateProc does not put
		// the child in a job object, so without this an editor crash leaves the worker holding its VRAM.
		ConfigObject->SetNumberField(TEXT("EditorProcessId"),
			static_cast<double>(FPlatformProcess::GetCurrentProcessId()));
		ConfigObject->SetNumberField(TEXT("MaxFrames"), MaxFrames);
		ConfigObject->SetNumberField(TEXT("MaxBones"), MaxBones);
		ConfigObject->SetNumberField(TEXT("MaxContactPoints"), MaxContactPoints);
		ConfigObject->SetStringField(TEXT("RequestJsonPath"), FileManager.ConvertToAbsolutePathForExternalAppForRead(*RequestJsonPath));
		ConfigObject->SetStringField(TEXT("ResultJsonPath"), FileManager.ConvertToAbsolutePathForExternalAppForRead(*ResultJsonPath));
		// The worker process runs with a different working directory, so all sys.path entries must be
		// absolute.
		ConfigObject->SetStringField(TEXT("LearningCorePythonPath"),
			FPaths::ConvertRelativePathToFull(Learning::Trainer::GetPythonContentPath(FPaths::EngineDir())));

		TArray<TSharedPtr<FJsonValue>> ExtraPaths;
		for (const FString& Path : Config.ExtraPythonPaths)
		{
			ExtraPaths.Add(MakeShared<FJsonValueString>(FPaths::ConvertRelativePathToFull(Path)));
		}
		ConfigObject->SetArrayField(TEXT("ExtraPythonPaths"), ExtraPaths);

		// Force UTF-8, the worker reads the file with encoding="utf-8" and the auto-detected encoding
		// would switch to UTF-16 as soon as a path contains a non-ASCII character.
		FString ConfigString;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ConfigString);
		FJsonSerializer::Serialize(ConfigObject, Writer);
		if (!FFileHelper::SaveStringToFile(ConfigString, *ConfigJsonPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOGF(LogAnimGenOffline, Error, "FAnimGenOfflineWorkerProcess - Failed to write worker config to '%ls'.", *ConfigJsonPath);
			return false;
		}

		const FString PythonExe = FileManager.ConvertToAbsolutePathForExternalAppForRead(
			*Learning::Trainer::GetPythonExecutablePath(FPaths::ProjectIntermediateDir()));
		const FString ScriptAbs = FileManager.ConvertToAbsolutePathForExternalAppForRead(*WorkerScriptPath);
		const FString ConfigAbs = FileManager.ConvertToAbsolutePathForExternalAppForRead(*ConfigJsonPath);
		const FString Arguments = FString::Printf(TEXT("\"%s\" \"%s\""), *ScriptAbs, *ConfigAbs);

		// Also confirm the process is still there, which catches a worker that starts and dies immediately.
		if (!Subprocess.Launch(PythonExe, Arguments) || !Subprocess.IsRunning())
		{
			// Pump Update so a process that already died is released, otherwise the next Launch trips its already launched ensure.
			Subprocess.Update();
			UE_LOGF(LogAnimGenOffline, Error,
				"FAnimGenOfflineWorkerProcess - Worker '%ls' failed to launch or exited immediately.", *PythonExe);
			return false;
		}

		bLaunched = true;
		bInitializing = true;
		UE_LOGF(LogAnimGenOffline, Display, "FAnimGenOfflineWorkerProcess - Launched worker '%ls'.", *ScriptAbs);
		return true;
	}

	bool FAnimGenOfflineWorkerProcess::WriteRequest(const FAnimGenOfflineInferenceInput& Input, int32 NumVariations)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();

		// Workers expect the description field to always exist, so keep it present even when unset.
		const FString* Description = Input.StringParams.Find(TEXT("description"));
		Object->SetStringField(TEXT("description"), Description ? *Description : FString());

		for (const TPair<FString, int32>& Pair : Input.IntParams)
		{
			Object->SetNumberField(Pair.Key, Pair.Value);
		}
		for (const TPair<FString, float>& Pair : Input.FloatParams)
		{
			Object->SetNumberField(Pair.Key, Pair.Value);
		}
		for (const TPair<FString, bool>& Pair : Input.BoolParams)
		{
			Object->SetBoolField(Pair.Key, Pair.Value);
		}
		for (const TPair<FString, FString>& Pair : Input.StringParams)
		{
			Object->SetStringField(Pair.Key, Pair.Value);
		}
		for (const TPair<FString, TArray<float>>& Pair : Input.FloatArrayParams)
		{
			TArray<TSharedPtr<FJsonValue>> Values;
			Values.Reserve(Pair.Value.Num());
			for (const float Value : Pair.Value)
			{
				Values.Add(MakeShared<FJsonValueNumber>(Value));
			}
			Object->SetArrayField(Pair.Key, MoveTemp(Values));
		}
		for (const TPair<FString, TArray<int32>>& Pair : Input.IntArrayParams)
		{
			TArray<TSharedPtr<FJsonValue>> Values;
			Values.Reserve(Pair.Value.Num());
			for (const int32 Value : Pair.Value)
			{
				Values.Add(MakeShared<FJsonValueNumber>(Value));
			}
			Object->SetArrayField(Pair.Key, MoveTemp(Values));
		}
		for (const TPair<FString, TArray<FString>>& Pair : Input.StringArrayParams)
		{
			TArray<TSharedPtr<FJsonValue>> Values;
			Values.Reserve(Pair.Value.Num());
			for (const FString& Value : Pair.Value)
			{
				Values.Add(MakeShared<FJsonValueString>(Value));
			}
			Object->SetArrayField(Pair.Key, MoveTemp(Values));
		}

		// The typed fields are written after the free form parameter bags because the last write wins
		// on a key collision, and the clamped counts are what keep the worker inside the shared buffers.
		Object->SetNumberField(TEXT("num_frames"), Input.NumFramesToGenerate);
		Object->SetNumberField(TEXT("frame_rate"), Input.ModelFrameRate);
		Object->SetBoolField(TEXT("use_trajectory"), Input.MovementSource == EAnimGenOfflineMovementSource::Sequencer);
		Object->SetNumberField(TEXT("num_variations"), NumVariations);

		// Force UTF-8, the worker reads the file with encoding="utf-8" and the auto-detected encoding
		// would switch to UTF-16 as soon as a prompt contains a non-ASCII character.
		FString RequestString;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&RequestString);
		FJsonSerializer::Serialize(Object, Writer);
		bRequestFilePending = true;
		if (!FFileHelper::SaveStringToFile(RequestString, *RequestJsonPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOGF(LogAnimGenOffline, Error, "FAnimGenOfflineWorkerProcess - Failed to write request to '%ls'.", *RequestJsonPath);
			DeleteRequestFile();
			return false;
		}
		return true;
	}

	void FAnimGenOfflineWorkerProcess::DeleteRequestFile()
	{
		// A failed delete keeps the flag set, so a later poll or shutdown tries again.
		if (IFileManager::Get().Delete(*RequestJsonPath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true))
		{
			bRequestFilePending = false;
		}
	}

	bool FAnimGenOfflineWorkerProcess::Submit(const FAnimGenOfflineWorkerLaunchConfig& Config, const FAnimGenOfflineInferenceInput& Input)
	{
		if (!Config.IsValid())
		{
			return false;
		}

		// A control request nobody waits for any more is acknowledged once it ended, so it never takes the result of the next job.
		if (ControlRequestState == EControlRequestState::Detached && GetStatus() != EStatus::Running)
		{
			FinishDetachedControlRequest();
		}
		if (bSharedMemoryAllocated && Control.View[CtrlStatus] == StatusRunning)
		{
			// A job is already in flight.
			return false;
		}
		if (ControlRequestState != EControlRequestState::None)
		{
			UE_LOGF(LogAnimGenOffline, Warning, "FAnimGenOfflineWorkerProcess - A control request of the worker has not been acknowledged yet, so it takes no new job.");
			return false;
		}

		const int32 NumFrames = Input.NumFramesToGenerate;
		if (NumFrames <= 0 || NumFrames > MaxFrames)
		{
			UE_LOGF(LogAnimGenOffline, Error, "FAnimGenOfflineWorkerProcess - Frame count %d outside the supported range (1..%d).", NumFrames,
				MaxFrames);
			return false;
		}

		// Variations pack variation-major into the fixed output buffers, so clamp the count to what fits and
		// warn when the request had to shrink. Workers without variation support ignore the field entirely.
		int32 NumVariations = FMath::Clamp(Input.NumVariations, 1, MaxVariations);
		if (NumVariations != Input.NumVariations)
		{
			UE_LOGF(LogAnimGenOffline, Warning,
				"FAnimGenOfflineWorkerProcess - Requested %d variations outside the supported range (1..%d). Generating %d variations instead.",
				Input.NumVariations, MaxVariations, NumVariations);
		}
		const int32 MaxVariationsForFrames = FMath::Max(1, MaxFrames / NumFrames);
		if (NumVariations > MaxVariationsForFrames)
		{
			UE_LOGF(LogAnimGenOffline, Warning,
				"FAnimGenOfflineWorkerProcess - %d variations of %d frames exceed the %d frame output budget. Generating %d variations instead.",
				NumVariations, NumFrames, MaxFrames, MaxVariationsForFrames);
			NumVariations = MaxVariationsForFrames;
		}

		if (!EnsureLaunched(Config))
		{
			return false;
		}

		// Copy the trajectory inputs into shared memory.
		if (Input.MovementSource == EAnimGenOfflineMovementSource::Sequencer)
		{
			const int32 PosCount = NumFrames * 3;
			const int32 OrientCount = NumFrames * 4;
			if (Input.TrajectoryPositions.Num() < PosCount || Input.TrajectoryOrientations.Num() < OrientCount)
			{
				UE_LOGF(LogAnimGenOffline, Error, "FAnimGenOfflineWorkerProcess - Trajectory buffers smaller than the frame count.");
				return false;
			}
			FMemory::Memcpy(TrajectoryPositions.View.GetData(), Input.TrajectoryPositions.GetData(), PosCount * sizeof(float));
			FMemory::Memcpy(TrajectoryOrientations.View.GetData(), Input.TrajectoryOrientations.GetData(), OrientCount * sizeof(float));
		}

		if (!WriteRequest(Input, NumVariations))
		{
			return false;
		}

		// Drop the previous result metadata so a worker crash cannot surface a stale result.
		IFileManager::Get().Delete(*ResultJsonPath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);

		// Clear the per-request control fields, then publish the new request id last so the worker
		// only observes a fully prepared request. The read-back caps are committed here too, past every
		// early return, so they always describe the request the worker actually received.
		LastRequestNumVariations = NumVariations;
		LastRequestNumFrames = NumFrames;
		Control.View[CtrlCancel] = 0;
		Control.View[CtrlProgress] = 0;
		Control.View[CtrlStatusCode] = 0;

		// Zero every published output count, so a worker that reports done without republishing them
		// can never get a previous request's counts read back as this request's data.
		Control.View[CtrlNumFramesOut] = 0;
		Control.View[CtrlNumBonesOut] = 0;
		Control.View[CtrlNumContactOut] = 0;
		Control.View[CtrlNumVariationsOut] = 0;
		FMemory::Memzero(StatusDetail.View.GetData(), StatusDetailNumBytes);
		Control.View[CtrlStatus] = StatusRunning;

		// Fence so every field above lands in shared memory before the id the worker triggers on.
		FPlatformMisc::MemoryBarrier();
		Control.View[CtrlRequestId] = ++LastRequestId;
		return true;
	}

	void FAnimGenOfflineWorkerProcess::Poll()
	{
		if (!bLaunched)
		{
			return;
		}

		const bool bRunning = Subprocess.Update();
		if (bInitializing && bSharedMemoryAllocated && Control.View[CtrlWorkerStarted] != 0)
		{
			bInitializing = false;
		}

		if (!bRunning)
		{
			bLaunched = false;
			bInitializing = false;
			if (bExitPending)
			{
				CompletePendingExit();
			}
			else if (bSharedMemoryAllocated && Control.View[CtrlStatus] == StatusRunning)
			{
				// The worker exited or crashed mid-job. Surface it as an error so the job does not hang.
				UE_LOGF(LogAnimGenOffline, Error, "FAnimGenOfflineWorkerProcess - Worker process exited unexpectedly during generation.");
				Control.View[CtrlStatus] = StatusError;
			}
		}

		// A control request nobody waits for any more ends here, so the next generation can start.
		if (ControlRequestState == EControlRequestState::Detached && (!bRunning || GetStatus() != EStatus::Running))
		{
			FinishDetachedControlRequest();
		}

		// The worker has read the request once it reported an outcome or exited, so its file is not needed any more. An
		// editor side acknowledge alone reads as idle while the worker may not have read the file yet, so it does not count.
		const EStatus Status = GetStatus();
		if (bRequestFilePending && (!bRunning || Status == EStatus::Done || Status == EStatus::Error || Status == EStatus::Cancelled))
		{
			DeleteRequestFile();
		}
	}

	FAnimGenOfflineWorkerProcess::EStatus FAnimGenOfflineWorkerProcess::GetStatus() const
	{
		if (!bSharedMemoryAllocated)
		{
			return EStatus::Idle;
		}
		switch (Control.View[CtrlStatus])
		{
		case StatusRunning: return EStatus::Running;
		case StatusDone: return EStatus::Done;
		case StatusError: return EStatus::Error;
		case StatusCancelled: return EStatus::Cancelled;
		default: return EStatus::Idle;
		}
	}

	bool FAnimGenOfflineWorkerProcess::IsRunning() const
	{
		return bLaunched && Subprocess.IsRunning();
	}

	const FString& FAnimGenOfflineWorkerProcess::GetWorkerScriptPath() const
	{
		return WorkerScriptPath;
	}

	float FAnimGenOfflineWorkerProcess::GetProgress() const
	{
		if (!bSharedMemoryAllocated)
		{
			return 0.0f;
		}
		return FMath::Clamp(Control.View[CtrlProgress] / 1000.0f, 0.0f, 1.0f);
	}

	uint64 FAnimGenOfflineWorkerProcess::GetGpuMemoryUsedBytes() const
	{
		// A worker that died keeps its last written value in shared memory, so only trust it while the
		// process is alive. The slot holds the worker's own torch allocator footprint in MiB.
		if (!bLaunched || !bSharedMemoryAllocated)
		{
			return 0;
		}

		constexpr uint64 BytesPerMiB = 1024 * 1024;
		return static_cast<uint64>(FMath::Max(static_cast<int32>(Control.View[CtrlGpuMemUsedMiB]), 0)) * BytesPerMiB;
	}

	int32 FAnimGenOfflineWorkerProcess::GetStatusCode() const
	{
		if (bInitializing)
		{
			return InitializingStatusCode;
		}
		if (!bSharedMemoryAllocated)
		{
			return 0;
		}
		return Control.View[CtrlStatusCode];
	}

	FAnimGenOfflineWorkerProcess::EModelState FAnimGenOfflineWorkerProcess::GetModelState(int32* OutDetailFlags) const
	{
		if (OutDetailFlags)
		{
			*OutDetailFlags = 0;
		}

		// A model only lives inside the worker process, so a worker that is gone holds none whatever it wrote last.
		if (!IsRunning() || !bSharedMemoryAllocated)
		{
			return EModelState::NotLoaded;
		}

		// The worker writes the flags before it enters Loaded and clears them after it leaves, as two separate
		// writes. A state that is the same before and after reading the flags means the pair belongs together.
		constexpr int32 MaxNumReads = 4;
		int32 StateValue = Control.View[CtrlModelState];
		int32 DetailFlags = 0;
		for (int32 ReadIndex = 0; ReadIndex < MaxNumReads; ++ReadIndex)
		{
			DetailFlags = Control.View[CtrlModelDetailFlags];
			const int32 StateValueAfter = Control.View[CtrlModelState];
			if (StateValueAfter == StateValue)
			{
				break;
			}
			StateValue = StateValueAfter;
		}

		switch (StateValue)
		{
		case ModelStateNotLoaded:
			return EModelState::NotLoaded;
		case ModelStateLoading:
			return EModelState::Loading;
		case ModelStateLoaded:
			if (OutDetailFlags)
			{
				*OutDetailFlags = DetailFlags;
			}
			return EModelState::Loaded;
		default:
			return EModelState::NotReported;
		}
	}

	FText FAnimGenOfflineWorkerProcess::GetStatusDetailText() const
	{
		if (!bSharedMemoryAllocated)
		{
			return FText();
		}

		// Copy out of shared memory and force a terminator, since the worker writes concurrently. A
		// torn read can only produce a transiently wrong string, which the next UI poll corrects.
		uint8 DetailBytes[StatusDetailNumBytes];
		FMemory::Memcpy(DetailBytes, StatusDetail.View.GetData(), StatusDetailNumBytes);
		DetailBytes[StatusDetailNumBytes - 1] = 0;
		return FText::FromString(FString(UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(DetailBytes))));
	}

	bool FAnimGenOfflineWorkerProcess::ReadOutput(FAnimGenOfflineInferenceOutput& Output)
	{
		Output = FAnimGenOfflineInferenceOutput();
		if (!bSharedMemoryAllocated)
		{
			return false;
		}

		// The frame count is untrusted worker input, but it is the inner stride of the bone-major bulk
		// layout, so unlike the variation count below it cannot be clamped: a clamped stride would slice
		// every bone at wrong offsets. The dimension check below rejects rogue counts outright, and a
		// successful result additionally has to agree with the requested count further down.
		const int32 NumFrames = static_cast<int32>(Control.View[CtrlNumFramesOut]);
		const int32 NumBones = Control.View[CtrlNumBonesOut];
		const int32 NumContact = Control.View[CtrlNumContactOut];

		// Workers without variation support never write the slot, and Submit resets it to zero per request,
		// so zero always reads as a single variation. The count is untrusted worker input, so it is capped
		// at the count Submit requested. A worker that also reports the count in the result JSON gets the
		// cross-check below, which logs both values; for one that omits the field the cap is silent.
		const int32 ReportedNumVariations = static_cast<int32>(Control.View[CtrlNumVariationsOut]);
		const int32 NumVariations = FMath::Clamp(ReportedNumVariations, 1, LastRequestNumVariations);

		// Bound every count into its shared buffer dimension before any size math, so rogue control block
		// values cannot reach the 64 bit products below, whatever the result code says. Zero stays legal
		// because Submit clears the slots, so a worker that fails before publishing reports zeros.
		if (NumFrames < 0 || NumBones < 0 || NumContact < 0 ||
			NumFrames > MaxFrames || NumBones > MaxBones || NumContact > MaxContactPoints)
		{
			UE_LOGF(LogAnimGenOffline, Error,
				"FAnimGenOfflineWorkerProcess - Control block counts (%d frames, %d bones, %d contact points) fall outside the shared buffer dimensions.",
				NumFrames, NumBones, NumContact);
			Output.ResultCode = -1;
			Output.ErrorMessage = TEXT("Worker control block counts fall outside the shared buffer dimensions.");
			return false;
		}

		// Read the result metadata (counts, names, result code) from the small result JSON.
		FString ResultString;
		TSharedPtr<FJsonObject> Root;
		if (FFileHelper::LoadFileToString(ResultString, *ResultJsonPath))
		{
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResultString);
			FJsonSerializer::Deserialize(Reader, Root);
		}
		if (!Root.IsValid())
		{
			UE_LOGF(LogAnimGenOffline, Error, "FAnimGenOfflineWorkerProcess - Failed to read result metadata.");
			Output.ResultCode = -1;
			return false;
		}

		Output.ResultCode = static_cast<int32>(Root->GetNumberField(TEXT("result_code")));
		Output.NumFrames = NumFrames;
		Output.FrameRate = static_cast<int32>(Root->GetNumberField(TEXT("frame_rate")));
		Output.NumVariations = NumVariations;
		Output.ErrorMessage = Root->GetStringField(TEXT("error_message"));

		const TArray<TSharedPtr<FJsonValue>>* BoneNamesJson = nullptr;
		if (Root->TryGetArrayField(TEXT("bone_names"), BoneNamesJson))
		{
			for (const TSharedPtr<FJsonValue>& Value : *BoneNamesJson)
			{
				Output.BoneNames.Add(Value->AsString());
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* ContactNamesJson = nullptr;
		if (Root->TryGetArrayField(TEXT("contact_point_names"), ContactNamesJson))
		{
			for (const TSharedPtr<FJsonValue>& Value : *ContactNamesJson)
			{
				Output.ContactPointNames.Add(Value->AsString());
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* RearJson = nullptr;
		if (Root->TryGetArrayField(TEXT("contact_rear_indices"), RearJson))
		{
			for (const TSharedPtr<FJsonValue>& Value : *RearJson)
			{
				Output.ContactRearIndices.Add(static_cast<int32>(Value->AsNumber()));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* FrontJson = nullptr;
		if (Root->TryGetArrayField(TEXT("contact_front_indices"), FrontJson))
		{
			for (const TSharedPtr<FJsonValue>& Value : *FrontJson)
			{
				Output.ContactFrontIndices.Add(static_cast<int32>(Value->AsNumber()));
			}
		}

		// The variation slicing in MakeVariationOutput strides by the JSON name counts while the bulk
		// arrays below are sized from the control block, so a successful result must agree on both.
		if (Output.ResultCode == 0 && (Output.BoneNames.Num() != NumBones || Output.ContactPointNames.Num() != NumContact))
		{
			UE_LOGF(LogAnimGenOffline, Error,
				"FAnimGenOfflineWorkerProcess - Result metadata names (%d bones, %d contact points) disagree with the control block counts (%d, %d).",
				Output.BoneNames.Num(), Output.ContactPointNames.Num(), NumBones, NumContact);
			Output.ResultCode = -1;
			Output.ErrorMessage = TEXT("Worker result metadata disagrees with the control block counts.");
			return false;
		}

		// The frame count feeds the same stride math, so a successful result must carry between one
		// frame and the requested count: zero means the worker reported done without publishing this
		// request's counts, and more would read stale bytes of an earlier larger request as data.
		if (Output.ResultCode == 0 && (NumFrames < 1 || NumFrames > LastRequestNumFrames))
		{
			UE_LOGF(LogAnimGenOffline, Error,
				"FAnimGenOfflineWorkerProcess - Result frame count (%d) disagrees with the requested count (%d).",
				NumFrames, LastRequestNumFrames);
			Output.ResultCode = -1;
			Output.ErrorMessage = TEXT("Worker result frame count disagrees with the requested count.");
			return false;
		}

		// The variation count strides the same bulk arrays. Older workers never report it in the result
		// JSON, but when present a successful result must agree with the control block value read above.
		int32 JsonNumVariations = 0;
		if (Output.ResultCode == 0 && Root->TryGetNumberField(TEXT("num_variations"), JsonNumVariations)
			&& JsonNumVariations != NumVariations)
		{
			UE_LOGF(LogAnimGenOffline, Error,
				"FAnimGenOfflineWorkerProcess - Result variation count (%d) disagrees with the request-capped control block count (%d, published as %d).",
				JsonNumVariations, NumVariations, ReportedNumVariations);
			Output.ResultCode = -1;
			Output.ErrorMessage = TEXT("Worker result variation count disagrees with the control block count.");
			return false;
		}

		// Read the bulk arrays out of shared memory. The counts come from the worker, so treat any
		// value that exceeds the shared buffer capacity as a protocol mismatch and fail the read.
		// The multiplications run in 64 bit because rogue counts could overflow int32.
		if (NumFrames > 0 && NumBones > 0)
		{
			const int64 PosCount = static_cast<int64>(NumVariations) * NumFrames * NumBones * 3;
			const int64 RotCount = static_cast<int64>(NumVariations) * NumFrames * NumBones * 4;
			if (PosCount > OutputPositions.View.Num() || RotCount > OutputRotations.View.Num())
			{
				UE_LOGF(LogAnimGenOffline, Error,
					"FAnimGenOfflineWorkerProcess - Worker output (%d variations, %d frames, %d bones) exceeds the shared buffer capacity.",
					NumVariations, NumFrames, NumBones);
				Output.ResultCode = -1;
				Output.ErrorMessage = TEXT("Worker output exceeds the shared buffer capacity.");
				return false;
			}
			Output.PositionValues.SetNumUninitialized(static_cast<int32>(PosCount));
			FMemory::Memcpy(Output.PositionValues.GetData(), OutputPositions.View.GetData(), PosCount * sizeof(float));
			Output.RotationValues.SetNumUninitialized(static_cast<int32>(RotCount));
			FMemory::Memcpy(Output.RotationValues.GetData(), OutputRotations.View.GetData(), RotCount * sizeof(float));
		}
		if (NumFrames > 0 && NumContact > 0)
		{
			const int64 FlagCount = static_cast<int64>(NumVariations) * NumFrames * NumContact;
			if (FlagCount > OutputContactFlags.View.Num())
			{
				UE_LOGF(LogAnimGenOffline, Error,
					"FAnimGenOfflineWorkerProcess - Worker contact flags (%d variations, %d frames, %d contact points) exceed the shared buffer capacity.",
					NumVariations, NumFrames, NumContact);
				Output.ResultCode = -1;
				Output.ErrorMessage = TEXT("Worker contact flag output exceeds the shared buffer capacity.");
				return false;
			}
			Output.ContactFlags.SetNumUninitialized(static_cast<int32>(FlagCount));
			FMemory::Memcpy(Output.ContactFlags.GetData(), OutputContactFlags.View.GetData(), FlagCount * sizeof(uint8));
		}

		return Output.ResultCode == 0;
	}

	void FAnimGenOfflineWorkerProcess::Acknowledge()
	{
		if (bSharedMemoryAllocated)
		{
			Control.View[CtrlStatus] = StatusIdle;
		}
	}

	bool FAnimGenOfflineWorkerProcess::SubmitControlRequest(const FAnimGenOfflineWorkerLaunchConfig& Config, const FAnimGenOfflineInferenceInput& Input)
	{
		if (ControlRequestState == EControlRequestState::Detached && GetStatus() != EStatus::Running)
		{
			FinishDetachedControlRequest();
		}
		if (ControlRequestState != EControlRequestState::None || !Submit(Config, Input))
		{
			return false;
		}
		ControlRequestState = EControlRequestState::Awaited;
		return true;
	}

	bool FAnimGenOfflineWorkerProcess::IsRunningControlRequest() const
	{
		return ControlRequestState != EControlRequestState::None;
	}

	bool FAnimGenOfflineWorkerProcess::ReadControlResult(int32& OutResultCode, FString& OutErrorMessage) const
	{
		OutResultCode = -1;
		OutErrorMessage.Reset();
		FString ResultString;
		TSharedPtr<FJsonObject> Root;
		if (FFileHelper::LoadFileToString(ResultString, *ResultJsonPath))
		{
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResultString);
			FJsonSerializer::Deserialize(Reader, Root);
		}
		if (!Root.IsValid())
		{
			return false;
		}
		double ResultCode = -1.0;
		Root->TryGetNumberField(TEXT("result_code"), ResultCode);
		Root->TryGetStringField(TEXT("error_message"), OutErrorMessage);
		OutResultCode = static_cast<int32>(ResultCode);
		return true;
	}

	void FAnimGenOfflineWorkerProcess::FinishControlRequest()
	{
		Acknowledge();
		ControlRequestState = EControlRequestState::None;
	}

	void FAnimGenOfflineWorkerProcess::FinishDetachedControlRequest()
	{
		// Nobody reads the result of a detached request, so a failure is written to the log instead of being dropped.
		const EStatus Status = GetStatus();
		int32 ResultCode = -1;
		FString ErrorMessage;
		if (Status == EStatus::Error)
		{
			if (!ReadControlResult(ResultCode, ErrorMessage) || ErrorMessage.IsEmpty())
			{
				ErrorMessage = TEXT("the worker wrote no reason, see the output log");
			}
			UE_LOGF(LogAnimGenOffline, Warning, "FAnimGenOfflineWorkerProcess - A control request that outlasted its wait failed with code %d: %ls",
				ResultCode, *ErrorMessage.Replace(TEXT("\n"), TEXT(" ")));
		}
		FinishControlRequest();
	}

	void FAnimGenOfflineWorkerProcess::DetachControlRequest()
	{
		if (ControlRequestState == EControlRequestState::Awaited)
		{
			ControlRequestState = EControlRequestState::Detached;
		}
	}

	void FAnimGenOfflineWorkerProcess::Cancel()
	{
		if (bSharedMemoryAllocated)
		{
			Control.View[CtrlCancel] = 1;
		}
	}

	bool FAnimGenOfflineWorkerProcess::RunBlocking(const FAnimGenOfflineWorkerLaunchConfig& Config,
	                                               const FAnimGenOfflineInferenceInput& Input,
	                                               FAnimGenOfflineInferenceOutput& Output,
	                                               const TFunction<void()>& ServiceCallback)
	{
		if (!Submit(Config, Input))
		{
			return false;
		}

		// Spin on the game thread until the worker finishes. Used by synchronous and batch generation,
		// which already block, so the editor freezing here matches the previous behavior. The deadline
		// bounds a worker that stays alive but stops progressing, which Poll cannot detect.
		const double DeadlineSeconds = FPlatformTime::Seconds() + BlockingRunTimeoutSeconds;
		bool bAbandoned = false;
		while (true)
		{
			Poll();
			if (ServiceCallback)
			{
				ServiceCallback();
			}
			const EStatus Status = GetStatus();
			if (Status != EStatus::Running)
			{
				break;
			}
			if (bSharedMemoryAllocated && Control.View[CtrlCancel] != 0)
			{
				UE_LOGF(LogAnimGenOffline, Warning,
					"FAnimGenOfflineWorkerProcess - Synchronous generation was cancelled while waiting on the worker.");
				Output.ErrorMessage = TEXT("Generation was cancelled.");
				bAbandoned = true;
				break;
			}
			if (FPlatformTime::Seconds() >= DeadlineSeconds)
			{
				UE_LOGF(LogAnimGenOffline, Error,
					"FAnimGenOfflineWorkerProcess - Worker did not finish within %.0f seconds, abandoning the request.",
					BlockingRunTimeoutSeconds);
				Output.ErrorMessage = TEXT("The inference worker did not finish in time.");

				// Ask a merely slow worker to stop so it stops holding the GPU for a dropped request.
				Cancel();
				bAbandoned = true;
				break;
			}
			FPlatformProcess::Sleep(0.005f);
		}

		const EStatus FinalStatus = GetStatus();
		bool bSuccess = false;
		if (!bAbandoned && FinalStatus == EStatus::Done)
		{
			bSuccess = ReadOutput(Output);
		}
		else
		{
			Output.ResultCode = -1;
		}
		Acknowledge();
		return bSuccess;
	}

	bool FAnimGenOfflineWorkerProcess::TerminateAndWait(bool bRequestCleanExit, double ReapWaitSeconds)
	{
		if (!bLaunched)
		{
			return true;
		}

		if (bRequestCleanExit && bSharedMemoryAllocated)
		{
			// Give the worker a brief chance to exit cleanly before the force terminate.
			Control.View[CtrlExit] = 1;
#if WITH_DEV_AUTOMATION_TESTS
			if (bSimulateSlowExitForTest)
			{
				bSimulateSlowExitForTest = false;
				return false;
			}
#endif
			for (int32 Attempt = 0; Attempt < 50 && Subprocess.IsRunning(); ++Attempt)
			{
				FPlatformProcess::Sleep(0.01f);
			}
		}

		Subprocess.Terminate();
		DeleteRequestFile();

		// Terminate does not wait for the OS to reap the process. Pump Update until it reports dead, so the death is
		// observed by an Update that releases the process, otherwise a relaunch would trip the already launched check.
		const double ReapDeadlineSeconds = FPlatformTime::Seconds() + ReapWaitSeconds;
		while (Subprocess.Update() && FPlatformTime::Seconds() < ReapDeadlineSeconds)
		{
			FPlatformProcess::Sleep(0.01f);
		}

		if (Subprocess.IsRunning())
		{
			return false;
		}

		bLaunched = false;
		bInitializing = false;
		if (bExitPending)
		{
			CompletePendingExit();
		}
		return true;
	}

	void FAnimGenOfflineWorkerProcess::CompletePendingExit()
	{
		bExitPending = false;
		UE_LOGF(LogAnimGenOffline, Display, "Inference worker stopped: Script={%ls} ShutdownSeconds=%.4f",
			*WorkerScriptPath, FPlatformTime::Seconds() - ExitPendingStartTime);
	}

	void FAnimGenOfflineWorkerProcess::Shutdown()
	{
		ControlRequestState = EControlRequestState::None;
		const bool bStopsRunningWorker = bLaunched && !bExitPending;
		const double StartTime = FPlatformTime::Seconds();

		// A worker already left exiting had its wait, so a repeated shutdown only checks whether it is gone.
		const double ReapWaitSeconds = bExitPending ? 0.0 : ShutdownReapWaitSeconds;
		const bool bExited = TerminateAndWait(/*bRequestCleanExit*/ true, ReapWaitSeconds);

		// The worker maps the regions itself, so releasing this side is safe while it is still exiting.
		FreeSharedMemory();
		if (!bStopsRunningWorker)
		{
			return;
		}

		if (bExited)
		{
			UE_LOGF(LogAnimGenOffline, Display, "Inference worker stopped: Script={%ls} ShutdownSeconds=%.4f",
				*WorkerScriptPath, FPlatformTime::Seconds() - StartTime);
			return;
		}

		BeginPendingExit(StartTime);
	}

	void FAnimGenOfflineWorkerProcess::BeginPendingExit(double ShutdownStartTime)
	{
		// Not an error: the worker was told to stop and only the OS teardown of its model is outstanding.
		bExitPending = true;
		bInitializing = false;
		ExitPendingStartTime = ShutdownStartTime;
		UE_LOGF(LogAnimGenOffline, Display,
			"Inference worker is still exiting after %.1f seconds and is reaped once it is gone: Script={%ls}",
			FPlatformTime::Seconds() - ShutdownStartTime, *WorkerScriptPath);
	}

	bool FAnimGenOfflineWorkerProcess::IsExiting() const
	{
		return bExitPending && IsRunning();
	}

#if WITH_DEV_AUTOMATION_TESTS
	void FAnimGenOfflineWorkerProcess::SimulateSlowExitForTest()
	{
		bSimulateSlowExitForTest = true;
	}

	bool FAnimGenOfflineWorkerProcess::IsExitPendingForTest() const
	{
		return bExitPending;
	}
#endif

	FAnimGenOfflineWorkerProcess* FAnimGenOfflineWorkerPool::FindOrAddWorker(const FAnimGenOfflineWorkerLaunchConfig& Config)
	{
		if (!Config.IsValid())
		{
			return nullptr;
		}

		const FString ScriptKey = FPaths::ConvertRelativePathToFull(Config.WorkerScriptPath);
		TUniquePtr<FAnimGenOfflineWorkerProcess>& Worker = WorkersByScriptPath.FindOrAdd(ScriptKey);
		if (!Worker.IsValid())
		{
			Worker = MakeUnique<FAnimGenOfflineWorkerProcess>(Config.WorkerScriptPath);
		}
		return Worker.Get();
	}

	FAnimGenOfflineWorkerProcess* FAnimGenOfflineWorkerPool::FindWorker(const FAnimGenOfflineWorkerLaunchConfig& Config) const
	{
		if (!Config.IsValid())
		{
			return nullptr;
		}
		const TUniquePtr<FAnimGenOfflineWorkerProcess>* Worker = WorkersByScriptPath.Find(FPaths::ConvertRelativePathToFull(Config.WorkerScriptPath));
		return Worker ? Worker->Get() : nullptr;
	}

	void FAnimGenOfflineWorkerPool::PollAll()
	{
		for (TPair<FString, TUniquePtr<FAnimGenOfflineWorkerProcess>>& Pair : WorkersByScriptPath)
		{
			Pair.Value->Poll();
		}
	}

	uint64 FAnimGenOfflineWorkerPool::GetGpuMemoryUsedBytes() const
	{
		// Each worker reports its own process footprint, so the pool total is the sum.
		uint64 TotalUsedBytes = 0;
		for (const TPair<FString, TUniquePtr<FAnimGenOfflineWorkerProcess>>& Pair : WorkersByScriptPath)
		{
			TotalUsedBytes += Pair.Value->GetGpuMemoryUsedBytes();
		}
		return TotalUsedBytes;
	}

	bool FAnimGenOfflineWorkerPool::IsAnyWorkerRunningControlRequest() const
	{
		for (const TPair<FString, TUniquePtr<FAnimGenOfflineWorkerProcess>>& Pair : WorkersByScriptPath)
		{
			if (Pair.Value.IsValid() && Pair.Value->IsRunningControlRequest())
			{
				return true;
			}
		}
		return false;
	}

	void FAnimGenOfflineWorkerPool::ForEachWorker(TFunctionRef<void(const FAnimGenOfflineWorkerProcess& Worker)> Visitor) const
	{
		for (const TPair<FString, TUniquePtr<FAnimGenOfflineWorkerProcess>>& Pair : WorkersByScriptPath)
		{
			if (Pair.Value.IsValid())
			{
				Visitor(*Pair.Value);
			}
		}
	}

	void FAnimGenOfflineWorkerPool::ShutdownAll()
	{
		// Keep the instances so cached worker pointers stay valid. A shut down worker is an empty
		// shell (no process, no shared memory) that relaunches on its next job.
		for (TPair<FString, TUniquePtr<FAnimGenOfflineWorkerProcess>>& Pair : WorkersByScriptPath)
		{
			Pair.Value->Shutdown();
		}
	}
}
