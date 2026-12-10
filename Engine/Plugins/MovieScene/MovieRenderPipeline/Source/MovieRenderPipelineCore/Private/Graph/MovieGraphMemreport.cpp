// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphMemreport.h"

#if !UE_BUILD_SHIPPING

#include "Engine/Engine.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieGraphTimeStepData.h"
#include "Graph/MovieGraphUtils.h"
#include "Graph/Nodes/MovieGraphDebugNode.h"
#include "HAL/FileManager.h"
#include "Misc/OutputDeviceArchiveWrapper.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineCoreModule.h"

namespace UE::MovieGraph::Private
{
	void CaptureMemreportForFrame(UMovieGraphPipeline* Pipeline, const FMovieGraphTimeStepData& TimeStepData)
	{
		if (!GEngine || !TimeStepData.EvaluatedConfig)
		{
			return;
		}

		const UMovieGraphDebugSettingNode* DebugSettings = TimeStepData.EvaluatedConfig->GetSettingForBranch<UMovieGraphDebugSettingNode>(UMovieGraphNode::GlobalsPinName);
		if (!DebugSettings || !DebugSettings->bCaptureMemreport)
		{
			return;
		}

		const bool bIsRendering = Pipeline->GetActiveShotList()[Pipeline->GetCurrentShotIndex()]->ShotInfo.State == EMovieRenderShotState::Rendering;

		// An un-overridden capture frame falls back to the first rendered frame, so enabling capture always produces a memreport.
		const bool bIsMemreportCorrectFrame = DebugSettings->bOverride_MemreportCaptureFrame
			? TimeStepData.RootFrameNumber == DebugSettings->MemreportCaptureFrame
			: TimeStepData.OutputFrameNumber == 0;
		if (!bIsRendering || !bIsMemreportCorrectFrame || !TimeStepData.bIsLastTemporalSampleForFrame)
		{
			return;
		}

		const FString FinalPath = UE::MovieGraph::Capture::PrepareCapturePath(Pipeline, TimeStepData.EvaluatedConfig, DebugSettings->MemreportFileNameFormat, TEXT("memreport"), true);

		// The engine only writes the report to a caller-provided output device when -log is passed; without it, the
		// report goes to a hardcoded path under Saved/Profiling/MemReports and this file name format would be ignored.
		const TUniquePtr<FArchive> FileAr(IFileManager::Get().CreateDebugFileWriter(*FinalPath));
		if (!FileAr)
		{
			UE_LOGF(LogMovieRenderPipeline, Warning, "Failed to create memreport file at %ls", *FinalPath);
			return;
		}

		// The wrapper does not own the archive, so it must be destroyed before FileAr flushes and closes the file
		// on scope exit, matching the declaration order UEngine::HandleMemReportDeferredCommand uses internally.
		FOutputDeviceArchiveWrapper FileArWrapper(FileAr.Get());

		const TCHAR* Args = DebugSettings->bFullMemreport ? TEXT("-log -full") : TEXT("-log");
		GEngine->HandleMemReportDeferredCommand(Args, FileArWrapper, Pipeline->GetWorld());

		// The -log path skips the engine's own "saving to" log line, so log the destination here.
		UE_LOGF(LogMovieRenderPipeline, Log, "Wrote memreport to %ls", *FinalPath);
	}
}

#endif	// UE_BUILD_SHIPPING
