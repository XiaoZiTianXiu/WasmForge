// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AgentAsyncBarrier.h"

#include "AssetCompilingManager.h"
#include "ContentStreaming.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "Misc/RunResult.h"
#include "ShaderCompiler.h"

DEFINE_LOG_CATEGORY_STATIC(LogAgentBarrier, Log, All);

namespace UE::AgentMode
{
	FString FAsyncWorkReport::ToString() const
	{
		return FString::Printf(TEXT("{\"complete\": %s, \"seconds\": %.2f, \"assets_compiled\": %d, \"shader_jobs\": %d, \"streaming_left\": %d}"),
			bComplete ? TEXT("true") : TEXT("false"), Seconds, AssetsCompiled, ShaderJobs, StreamingRequestsLeft);
	}

	FAsyncWorkReport WaitForAsyncWork(double TimeoutSeconds)
	{
		check(IsInGameThread());
		FAsyncWorkReport Report;
		const double Start = FPlatformTime::Seconds();
		const double End = Start + FMath::Max(TimeoutSeconds, 0.0);
		Report.AssetsCompiled = FAssetCompilingManager::Get().GetNumRemainingAssets();
		Report.ShaderJobs = GShaderCompilingManager ? GShaderCompilingManager->GetNumRemainingJobs() : 0;
		// shaders and assets feed each other (a mesh needs its material's shaders): loop until both are idle or time is up.
		// No FinishAllCompilation: it blocks until everything is done and ignores the limit. Each pass
		// takes what finished and sends the hang watchdog a heartbeat, since this wait has its own limit.
		while (FPlatformTime::Seconds() < End)
		{
			FAssetCompilingManager::Get().ProcessAsyncTasks(true);
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->ProcessAsyncResults(true, false);
			}
			const bool bShadersIdle = !GShaderCompilingManager || GShaderCompilingManager->GetNumRemainingJobs() == 0;
			if (bShadersIdle && FAssetCompilingManager::Get().GetNumRemainingAssets() == 0)
			{
				break;
			}
			UE::RunResult::NoteGameThreadHeartBeat();
			FPlatformProcess::SleepNoStats(0.01f);
		}
		const float StreamingLimit = float(FMath::Max(End - FPlatformTime::Seconds(), 0.0));
		Report.StreamingRequestsLeft = IStreamingManager::Get().BlockTillAllRequestsFinished(StreamingLimit, false);
		Report.Seconds = FPlatformTime::Seconds() - Start;
		Report.bComplete = Report.StreamingRequestsLeft == 0 && FAssetCompilingManager::Get().GetNumRemainingAssets() == 0
			&& (!GShaderCompilingManager || GShaderCompilingManager->GetNumRemainingJobs() == 0);
		UE_LOGF(LogAgentBarrier, Display, "Agent.WaitForAsyncWork %ls", *Report.ToString());
		UE::RunResult::Marker(TEXT("BARRIER"), Report.ToString());
		return Report;
	}
}

static FAutoConsoleCommand GAgentWaitForAsyncWork(
	TEXT("Agent.WaitForAsyncWork"),
	TEXT("UE 5.9: finish asset compilation, shader compilation and streaming requests before the next step. Optional argument: time limit in seconds (default 300)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const double Timeout = Args.Num() > 0 ? FCString::Atod(*Args[0]) : 300.0;
		UE::AgentMode::WaitForAsyncWork(Timeout > 0.0 ? Timeout : 300.0);
	}));
