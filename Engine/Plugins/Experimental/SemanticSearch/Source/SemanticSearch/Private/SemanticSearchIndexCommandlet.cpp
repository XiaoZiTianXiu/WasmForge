// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SemanticSearchIndexCommandlet.h"

#include "AssetProcessorManager.h"
#include "AssetProcessors/AssetProcessorUtils.h"
#include "HybridSearchIndex.h"
#include "ISemanticSearchModule.h"
#include "SemanticSearchModule.h"

#include "AssetCompilingManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/ConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ShaderCompiler.h"
#include "Containers/Ticker.h"

#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogSemanticSearchCommandlet, Log, All);

USemanticSearchIndexCommandlet::USemanticSearchIndexCommandlet()
{
	// IsClient=true allocates a real FScene, required for SceneCapture2D / FAssetPreviewScene to
	// render headlessly when the slow path dispatches CaptureVisuals. Caller must additionally pass
	// -AllowCommandletRendering on the command line.
	IsClient = true;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 USemanticSearchIndexCommandlet::Main(const FString& Params)
{
	using namespace UE::SemanticSearch;

	LogSemanticSearch.SetVerbosity(ELogVerbosity::Verbose);
	LogSemanticSearchCommandlet.SetVerbosity(ELogVerbosity::Verbose);

	// Parse timeout (default 4 hours)
	int32 TimeoutSeconds = 14400;
	FParse::Value(*Params, TEXT("-Timeout="), TimeoutSeconds);

	// Parse -SlowPath=<off|fallback|force>. Default: off (fast-only).
	FString SlowPathArg;
	ESlowPathMode SlowPathMode = ESlowPathMode::Disabled;
	const TCHAR* SlowPathLabel = TEXT("off");
	if (FParse::Value(*Params, TEXT("-SlowPath="), SlowPathArg))
	{
		if (SlowPathArg.Equals(TEXT("fallback"), ESearchCase::IgnoreCase))
		{
			SlowPathMode = ESlowPathMode::Fallback;
			SlowPathLabel = TEXT("fallback");
		}
		else if (SlowPathArg.Equals(TEXT("force"), ESearchCase::IgnoreCase))
		{
			SlowPathMode = ESlowPathMode::Force;
			SlowPathLabel = TEXT("force");
		}
		else if (!SlowPathArg.Equals(TEXT("off"), ESearchCase::IgnoreCase))
		{
			UE_LOG(LogSemanticSearchCommandlet, Warning, TEXT("Unrecognised -SlowPath=%s; defaulting to off"), *SlowPathArg);
		}
	}

	UE_LOG(LogSemanticSearchCommandlet, Log, TEXT("SemanticSearchIndex commandlet starting (timeout=%ds, slowPath=%s)"),
		TimeoutSeconds, SlowPathLabel);

	// 1. Wait for asset registry to finish scanning
	UE_LOG(LogSemanticSearchCommandlet, Log, TEXT("Waiting for asset registry..."));
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	AssetRegistry.SearchAllAssets(/*bSynchronousSearch=*/true);
	UE_LOG(LogSemanticSearchCommandlet, Log, TEXT("Asset registry loaded"));

	FAssetProcessorManager::Get().SetSlowPathMode(SlowPathMode);

	// 2. Kick off full indexing
	ISemanticSearchModule& Module = ISemanticSearchModule::Get();
	Module.IndexAllAssets(/*bForceBuild=*/true);

	// 3. Pump engine systems until indexing completes or timeout
	const double StartTime = FPlatformTime::Seconds();
	const float DeltaTime = 0.05f;

	UE_LOG(LogSemanticSearchCommandlet, Log, TEXT("Indexing in progress, pumping engine systems..."));

	while (Module.IsIndexingInProgress())
	{
		const double Elapsed = FPlatformTime::Seconds() - StartTime;
		if (Elapsed > static_cast<double>(TimeoutSeconds))
		{
			UE_LOG(LogSemanticSearchCommandlet, Error, TEXT("Indexing timed out after %d seconds"), TimeoutSeconds);
			Module.CancelIndexing();
			FHybridSearchIndex::Get().StopCommandQueue();
			return 1;
		}

		// Drain async asset compilation (static meshes, skeletal meshes, textures) so slow-path
		// renders see fully-built data instead of compiling placeholders.
		FAssetCompilingManager::Get().ProcessAsyncTasks();

		// Drain async shader compilation; CaptureVisuals' SceneCapture2D needs shaders ready.
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->ProcessAsyncResults(false, false);
		}

		// Tick HTTP so embedding requests complete
		FHttpModule::Get().GetHttpManager().Tick(DeltaTime);

		// Tick async tasks (DDC, FCaptureVisuals callbacks scheduled via FTSTicker, etc.)
		FTSTicker::GetCoreTicker().Tick(DeltaTime);

		// Process game-thread tasks dispatched via AsyncTask(ENamedThreads::GameThread, ...)
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);

		FPlatformProcess::Sleep(DeltaTime);
	}

	const double ElapsedTotal = FPlatformTime::Seconds() - StartTime;

	// Log final stats
	FSemanticSearchIndexStats Stats = FHybridSearchIndex::Get().GetCachedIndexStats();
	UE_LOG(LogSemanticSearchCommandlet, Log, TEXT("Indexing complete in %.1fs (vector: %d, BM25: %d, failed: %d, preprocessor-rejected: %d)"),
		ElapsedTotal, Stats.VectorCount, Stats.BM25Count, Stats.FailedCount, Stats.PreProcessorFailedCount);

	// 4. Drain the command queue and shut down
	FHybridSearchIndex::Get().StopCommandQueue();
	return 0;
}
