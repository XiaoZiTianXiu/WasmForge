// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphRHIResourceSnapshot.h"

#include "DynamicRHI.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieGraphTimeStepData.h"
#include "Graph/MovieGraphUtils.h"
#include "Graph/Nodes/MovieGraphDebugNode.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProperties.h"
#include "Misc/CoreDelegates.h"
#include "Misc/EngineVersion.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineCoreModule.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "RHIResourceSnapshot.h"

#if WITH_EDITOR
#include "RenderResourceViewerModule.h"
#endif

namespace UE::MovieGraph::Private
{
	/** Shared state for best-effort RHI resource snapshot callbacks. */
	class FMovieGraphRHIResourceSnapshotterState
	{
	public:
		/** Enables or disables callback handling and resets the one-shot capture guard on state changes. */
		void SetEnabled(const bool bInEnabled)
		{
			FScopeLock Lock(&CriticalSection);
			if (bInEnabled == bEnabled)
			{
				return;
			}

			bEnabled = bInEnabled;
			bHasCaptured = false;
		}

		/** Updates the snapshot output path and base metadata used by the next callback. */
		void Update(const FString& InFilename, UE::RHIResourceSnapshot::FMetadata&& InMetadata)
		{
			FScopeLock Lock(&CriticalSection);
			Filename = InFilename;
			Metadata = MoveTemp(InMetadata);
		}

		/** Writes the snapshot once when the RHI reports a GPU OOM. */
		void OnGPUOutOfMemory(const uint64 InVRAMBudgetBytes, const uint64 InVRAMUsageBytes)
		{
			FString FilenameToWrite;
			UE::RHIResourceSnapshot::FMetadata MetadataToWrite;
			{
				FScopeLock Lock(&CriticalSection);
				if (!bEnabled || bHasCaptured || Filename.IsEmpty())
				{
					return;
				}

				bHasCaptured = true;
				FilenameToWrite = Filename;
				MetadataToWrite = Metadata;
			}

			MetadataToWrite.CaptureReason = TEXT("GPUOOM");
			MetadataToWrite.VRAMBudgetBytes = InVRAMBudgetBytes;
			MetadataToWrite.VRAMUsageBytes = InVRAMUsageBytes;
			MetadataToWrite.Timestamp = FDateTime::UtcNow().ToIso8601();

			FString Error;
			if (UE::RHIResourceSnapshot::WriteTrackedResourcesToFile(FilenameToWrite, MetadataToWrite, &Error))
			{
				UE_LOGF(LogMovieRenderPipeline, Log, "Wrote RHI resource snapshot for GPU OOM to %ls", *FilenameToWrite);
			}
			else
			{
				UE_LOGF(LogMovieRenderPipeline, Error, "Failed to write RHI resource snapshot for GPU OOM to %ls: %ls", *FilenameToWrite, *Error);
			}
		}

	private:
		/** Protects pending snapshot data because callbacks may occur off the game thread. */
		FCriticalSection CriticalSection;

		/** The destination file path for the snapshot write. */
		FString Filename;

		/** Latest metadata to store with the snapshot, updated as render frames progress. */
		UE::RHIResourceSnapshot::FMetadata Metadata;

		/** Whether this snapshotter should respond to callbacks. */
		bool bEnabled = false;

		/** Prevents repeated snapshot writes from multiple callback broadcasts. */
		bool bHasCaptured = false;
	};
	
	FMovieGraphRHIResourceSnapshotter::FMovieGraphRHIResourceSnapshotter()
		: State(MakeShared<FMovieGraphRHIResourceSnapshotterState, ESPMode::ThreadSafe>())
	{
		// The GPU OOM delegate is not thread-safe, so avoid removing from it during shutdown. AddSP keeps this lifetime-safe.
		FCoreDelegates::GetGPUOutOfMemoryDelegate().AddSP(State, &FMovieGraphRHIResourceSnapshotterState::OnGPUOutOfMemory);
	}
	
	FMovieGraphRHIResourceSnapshotter::~FMovieGraphRHIResourceSnapshotter()
	{
		State->SetEnabled(false);
	}
	
	void FMovieGraphRHIResourceSnapshotter::SetEnabled(const bool bInEnabled)
	{
		State->SetEnabled(bInEnabled);
	}
	
	void FMovieGraphRHIResourceSnapshotter::Update(const FString& InFilename, UE::RHIResourceSnapshot::FMetadata&& InMetadata)
	{
		State->Update(InFilename, MoveTemp(InMetadata));
	}

	/** Builds common metadata for both explicit frame captures and callback-triggered captures. */
	static UE::RHIResourceSnapshot::FMetadata BuildRHIResourceSnapshotMetadata(const FString& CaptureReason, const FString& CaptureName, const int32 OutputFrameNumber, const uint64 VRAMBudgetBytes, const uint64 VRAMUsageBytes)
	{
		UE::RHIResourceSnapshot::FMetadata Metadata;
		Metadata.CaptureName = CaptureName;
		Metadata.CaptureReason = CaptureReason;
		Metadata.Timestamp = FDateTime::UtcNow().ToIso8601();
		Metadata.RHIName = GDynamicRHI ? FString(GDynamicRHI->GetName()) : TEXT("Unknown");
		Metadata.PlatformName = FPlatformProperties::IniPlatformName();
		Metadata.EngineVersion = FEngineVersion::Current().ToString();
		Metadata.OutputFrameNumber = OutputFrameNumber;
		Metadata.VRAMBudgetBytes = VRAMBudgetBytes;
		Metadata.VRAMUsageBytes = VRAMUsageBytes;

		return Metadata;
	}

	/** Lazily creates the snapshotter so delegate registration only happens when snapshot capture is needed. */
	static FMovieGraphRHIResourceSnapshotter& GetOrCreateRHIResourceSnapshotter(TUniquePtr<FMovieGraphRHIResourceSnapshotter>& RHIResourceSnapshotter)
	{
		if (!RHIResourceSnapshotter.IsValid())
		{
			RHIResourceSnapshotter = MakeUnique<FMovieGraphRHIResourceSnapshotter>();
		}

		return *RHIResourceSnapshotter;
	}
	
	void SetRHIResourceSnapshotterEnabled(TUniquePtr<FMovieGraphRHIResourceSnapshotter>& RHIResourceSnapshotter, const bool bInEnabled)
	{
		if (!bInEnabled && !RHIResourceSnapshotter.IsValid())
		{
			return;
		}

		GetOrCreateRHIResourceSnapshotter(RHIResourceSnapshotter).SetEnabled(bInEnabled);
	}

#if !UE_BUILD_SHIPPING
	FMovieGraphRHIResourceSnapshotFrameState PrepareRHIResourceSnapshotForFrame(UMovieGraphPipeline* Pipeline, const FMovieGraphTimeStepData& TimeStepData, TUniquePtr<FMovieGraphRHIResourceSnapshotter>& RHIResourceSnapshotter)
	{
		FMovieGraphRHIResourceSnapshotFrameState FrameState;
		if (!TimeStepData.EvaluatedConfig)
		{
			SetRHIResourceSnapshotterEnabled(RHIResourceSnapshotter, false);
			return FrameState;
		}

		const UMovieGraphDebugSettingNode* DebugSettings = TimeStepData.EvaluatedConfig->GetSettingForBranch<UMovieGraphDebugSettingNode>(UMovieGraphNode::GlobalsPinName);
		if (!DebugSettings)
		{
			SetRHIResourceSnapshotterEnabled(RHIResourceSnapshotter, false);
			return FrameState;
		}

		if (DebugSettings->bCaptureRHIResourceSnapshotOnGPUOOM)
		{
			const FString FinalPath = UE::MovieGraph::Capture::PrepareCapturePath(Pipeline, TimeStepData.EvaluatedConfig, DebugSettings->RHIResourceSnapshotOOMFileNameFormat, TEXT("rhiresourcesnapshot"), true);
			const FString CaptureName = FString::Printf(TEXT("OOM Frame %d"), TimeStepData.RootFrameNumber.Value);
			UE::RHIResourceSnapshot::FMetadata Metadata = BuildRHIResourceSnapshotMetadata(TEXT("GPUOOM"), CaptureName, TimeStepData.OutputFrameNumber, 0, 0);

			FMovieGraphRHIResourceSnapshotter& Snapshotter = GetOrCreateRHIResourceSnapshotter(RHIResourceSnapshotter);
			Snapshotter.Update(FinalPath, MoveTemp(Metadata));
			Snapshotter.SetEnabled(true);
		}
		else
		{
			SetRHIResourceSnapshotterEnabled(RHIResourceSnapshotter, false);
		}

		const bool bIsRendering = Pipeline->GetActiveShotList()[Pipeline->GetCurrentShotIndex()]->ShotInfo.State == EMovieRenderShotState::Rendering;

		// An un-overridden capture frame falls back to the first rendered frame, so enabling capture always produces a snapshot.
		const bool bIsRHIResourceSnapshotCorrectFrame = DebugSettings->bOverride_RHIResourceSnapshotCaptureFrame
			? TimeStepData.RootFrameNumber == DebugSettings->RHIResourceSnapshotCaptureFrame
			: TimeStepData.OutputFrameNumber == 0;
		if (bIsRendering && DebugSettings->bCaptureRHIResourceSnapshot && bIsRHIResourceSnapshotCorrectFrame && TimeStepData.bIsLastTemporalSampleForFrame)
		{
			FrameState.bWriteSnapshot = true;
			FrameState.SnapshotPath = UE::MovieGraph::Capture::PrepareCapturePath(Pipeline, TimeStepData.EvaluatedConfig, DebugSettings->RHIResourceSnapshotFileNameFormat, TEXT("rhiresourcesnapshot"), true);
			FrameState.CaptureName = FString::Printf(TEXT("Frame %d"), TimeStepData.RootFrameNumber.Value);
			FrameState.OutputFrameNumber = TimeStepData.OutputFrameNumber;
		}

		return FrameState;
	}
	
	void WriteRHIResourceSnapshotForFrame(const FMovieGraphRHIResourceSnapshotFrameState& FrameState, const TSharedRef<FString, ESPMode::ThreadSafe>& LastRHIResourceSnapshotPath)
	{
		if (!FrameState.bWriteSnapshot)
		{
			return;
		}

		LastRHIResourceSnapshotPath->Reset();

		ENQUEUE_RENDER_COMMAND(MovieGraphWriteRHIResourceSnapshot)(
			[FrameState, LastRHIResourceSnapshotPath](FRHICommandListImmediate& RHICmdList)
			{
				// Resource tracking registration happens on the RHI thread during command translation, so flush it
				// first or the snapshot can miss resources created for the frame being captured.
				RHICmdList.ImmediateFlush(EImmediateFlushType::FlushRHIThread);

				uint64 VRAMBudgetBytes = 0;
				uint64 VRAMUsageBytes = 0;
				if (GDynamicRHI)
				{
					FRHIMemoryStats MemoryStats;
					RHIGetMemoryStats(MemoryStats);
					VRAMBudgetBytes = MemoryStats.BudgetLocal;
					VRAMUsageBytes = MemoryStats.UsedLocal;
				}

				const UE::RHIResourceSnapshot::FMetadata Metadata = BuildRHIResourceSnapshotMetadata(TEXT("MRG"), FrameState.CaptureName, FrameState.OutputFrameNumber, VRAMBudgetBytes, VRAMUsageBytes);

				FString Error;
				if (UE::RHIResourceSnapshot::WriteTrackedResourcesToFile(FrameState.SnapshotPath, Metadata, &Error))
				{
					*LastRHIResourceSnapshotPath = FrameState.SnapshotPath;
					UE_LOGF(LogMovieRenderPipeline, Log, "Wrote RHI resource snapshot to %ls", *FrameState.SnapshotPath);
				}
				else
				{
					UE_LOGF(LogMovieRenderPipeline, Warning, "Failed to write RHI resource snapshot to %ls: %ls", *FrameState.SnapshotPath, *Error);
				}
			});
	}
#endif	// UE_BUILD_SHIPPING

#if WITH_EDITOR
	bool ShouldOpenRHIResourceSnapshotInRenderResourceViewer(const UMovieGraphEvaluatedConfig* PostRenderEvaluatedGraph)
	{
		if (!PostRenderEvaluatedGraph)
		{
			return false;
		}

		constexpr bool bIncludeCDOs = false;
		constexpr bool bExactMatch = true;
		const UMovieGraphDebugSettingNode* DebugSetting = PostRenderEvaluatedGraph->GetSettingForBranch<UMovieGraphDebugSettingNode>(UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch);
		return DebugSetting && DebugSetting->bCaptureRHIResourceSnapshot && DebugSetting->bOpenRHIResourceSnapshotAfterRender;
	}
	
	void OpenRHIResourceSnapshotInRenderResourceViewer(const FString& SnapshotPath)
	{
		if (SnapshotPath.IsEmpty())
		{
			UE_LOGF(LogMovieRenderPipeline, Warning, "Render Resource Viewer was requested, but no RHI resource snapshot was successfully written.");
			return;
		}

		FString Error;
		FRenderResourceViewerModule& RenderResourceViewerModule = FModuleManager::LoadModuleChecked<FRenderResourceViewerModule>(TEXT("RenderResourceViewer"));
		if (!RenderResourceViewerModule.OpenSnapshotFile(SnapshotPath, &Error))
		{
			UE_LOGF(LogMovieRenderPipeline, Warning, "Failed to open RHI resource snapshot in Render Resource Viewer: %ls", *Error);
		}
	}
#endif	// WITH_EDITOR
}
