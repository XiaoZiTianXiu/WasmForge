// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureVisuals/CaptureVisualsCommandlet.h"

#include "ISemanticSearchModule.h"
#include "Interfaces/IEmbeddingProvider.h"
#include "CaptureVisuals/CaptureVisualsCommand.h"

#include "AssetCompilingManager.h"
#include "Async/TaskGraphInterfaces.h"
#include "ShaderCompiler.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/ThreadSafeCounter.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogSemanticSearchCaptureCommandlet, Log, All);

USemanticSearchCaptureCommandlet::USemanticSearchCaptureCommandlet()
{
	// IsClient=true allocates a real FScene, required for SceneCapture2D in commandlet mode.
	IsClient = true;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 USemanticSearchCaptureCommandlet::Main(const FString& Params)
{
	// -AssetList=<path> — required; one object path per line
	FString AssetListPath;
	if (!FParse::Value(*Params, TEXT("-AssetList="), AssetListPath))
	{
		UE_LOG(LogSemanticSearchCaptureCommandlet, Error,
			TEXT("Missing required argument: -AssetList=<path/to/assets.txt>"));
		return 1;
	}

	// -Timeout=<seconds> — optional; default 1 hour. Clamped to >= 1 because
	// values <= 0 would make the pump loop exit on its very first iteration
	// (Elapsed > 0 trivially true after any sleep), aborting before any work
	// can run. OrbitNumShots below applies the same defensive clamp.
	int32 TimeoutSeconds = 3600;
	FParse::Value(*Params, TEXT("-Timeout="), TimeoutSeconds);
	if (TimeoutSeconds <= 0)
	{
		UE_LOG(LogSemanticSearchCaptureCommandlet, Warning,
			TEXT("-Timeout=%d is non-positive; clamping to 1 second."), TimeoutSeconds);
		TimeoutSeconds = 1;
	}

	// -WithCaption — optional; enables caption, embedding, and JSON output
	const bool bWithCaption = FParse::Param(*Params, TEXT("WithCaption"));

	// -OnlyThumbnail — optional; use AssetThumbnail instead of orbit/animation
	const bool bOnlyThumbnail = FParse::Param(*Params, TEXT("OnlyThumbnail"));

	// -OrbitNumShots=<N> — optional; number of orbit shots per asset (default 2)
	int32 OrbitNumShots = 2;
	FParse::Value(*Params, TEXT("-OrbitNumShots="), OrbitNumShots);
	OrbitNumShots = FMath::Max(1, OrbitNumShots);

	// Read asset paths (one per line, blank lines ignored)
	FString FileContent;
	if (!FFileHelper::LoadFileToString(FileContent, *AssetListPath))
	{
		UE_LOG(LogSemanticSearchCaptureCommandlet, Error,
			TEXT("Could not read asset list file: %s"), *AssetListPath);
		return 1;
	}

	TArray<FString> ObjectPaths;
	FileContent.ParseIntoArrayLines(ObjectPaths, /*bCullEmpty=*/true);
	if (ObjectPaths.IsEmpty())
	{
		UE_LOG(LogSemanticSearchCaptureCommandlet, Error,
			TEXT("Asset list is empty: %s"), *AssetListPath);
		return 1;
	}

	UE_LOG(LogSemanticSearchCaptureCommandlet, Log,
		TEXT("SemanticSearchCapture: %d asset(s), timeout=%ds, WithCaption=%s, OnlyThumbnail=%s, OrbitNumShots=%d"),
		ObjectPaths.Num(), TimeoutSeconds,
		bWithCaption   ? TEXT("true") : TEXT("false"),
		bOnlyThumbnail ? TEXT("true") : TEXT("false"),
		OrbitNumShots);

	// Output directory — use timestamp passed from the in-editor spawner if available so both sides agree on the path.
	FString Timestamp;
	if (!FParse::Value(*Params, TEXT("-Timestamp="), Timestamp) || Timestamp.IsEmpty())
	{
		Timestamp = FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H-%M-%S"));
	}
	const FString BaseDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SemanticSearchCapture"), Timestamp);
	IFileManager::Get().MakeDirectory(*BaseDir, /*Tree=*/true);
	UE_LOG(LogSemanticSearchCaptureCommandlet, Log, TEXT("Output: %s"), *BaseDir);

	TSharedRef<FThreadSafeCounter> Pending = MakeShared<FThreadSafeCounter>();

	if (bWithCaption)
	{
		TSharedPtr<UE::SemanticSearch::IEmbeddingProvider> Provider =
			UE::SemanticSearch::ISemanticSearchModule::Get().GetEmbeddingProvider();
		if (!Provider.IsValid())
		{
			UE_LOG(LogSemanticSearchCaptureCommandlet, Warning,
				TEXT("No embedding provider available — caption and embedding will be skipped."));
		}
		RunCaptureWithCaptions(ObjectPaths, BaseDir, Provider, Pending, OrbitNumShots, bOnlyThumbnail);
	}
	else
	{
		RunCaptureOnly(ObjectPaths, BaseDir, Pending, OrbitNumShots, bOnlyThumbnail);
	}

	const int32 Dispatched = Pending->GetValue();
	if (Dispatched == 0)
	{
		UE_LOG(LogSemanticSearchCaptureCommandlet, Warning,
			TEXT("No assets dispatched — all paths failed to load or were unsupported types."));
		return 1;
	}

	UE_LOG(LogSemanticSearchCaptureCommandlet, Log,
		TEXT("%d asset(s) dispatched, pumping engine..."), Dispatched);

	const double StartTime = FPlatformTime::Seconds();
	const float  DeltaTime = 0.05f;

	while (Pending->GetValue() > 0)
	{
		const double Elapsed = FPlatformTime::Seconds() - StartTime;
		if (Elapsed > static_cast<double>(TimeoutSeconds))
		{
			UE_LOG(LogSemanticSearchCaptureCommandlet, Error,
				TEXT("Timed out after %ds with %d asset(s) still pending."),
				TimeoutSeconds, Pending->GetValue());
			return 1;
		}

		FAssetCompilingManager::Get().ProcessAsyncTasks();
		if (GShaderCompilingManager) GShaderCompilingManager->ProcessAsyncResults(false, false);
		FHttpModule::Get().GetHttpManager().Tick(DeltaTime);
		FTSTicker::GetCoreTicker().Tick(DeltaTime);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::Sleep(DeltaTime);
	}

	UE_LOG(LogSemanticSearchCaptureCommandlet, Log,
		TEXT("All %d asset(s) complete in %.1fs."),
		Dispatched, FPlatformTime::Seconds() - StartTime);
	return 0;
}
