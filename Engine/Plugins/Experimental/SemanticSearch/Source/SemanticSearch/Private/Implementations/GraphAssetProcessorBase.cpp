// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Implementations/GraphAssetProcessorBase.h"

#include "AssetRegistry/AssetData.h"
#include "Async/Async.h"
#include "DerivedDataRequestOwner.h"
#include "Dom/JsonObject.h"
#include "HybridSearchIndex.h"
#include "Misc/Guid.h"
#include "SemanticSearchModule.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::SemanticSearch
{

void FGraphAssetProcessorBase::GenerateCaptionRequest(
	const TSharedRef<const FAssetData>& InAsset,
	bool bUseSlowPath,
	DerivedData::FRequestOwner& RequestOwner,
	FOnRequestComplete OnRequestComplete) const
{
	if (IsEngineExitRequested())
	{
		OnRequestComplete(false, FCaptionRequest(), FString(), EAssetIndexFailureReason::PreProcessor);
		return;
	}

	// No fast path: asset loading required.
	if (!bUseSlowPath)
	{
		OnRequestComplete(false, FCaptionRequest(), FString(TEXT("Graph asset processor requires slow path")), EAssetIndexFailureReason::PreProcessor);
		return;
	}

	// CanLoadAsset performs AR enumeration which is game-thread-only — wrap the completion in a
	// shared ref so both the GT pre-load gate and the worker continuation can invoke it.
	TSharedRef<FOnRequestComplete> SharedOnComplete = MakeShared<FOnRequestComplete>(MoveTemp(OnRequestComplete));

	auto BuildOnWorker = [InAsset, &RequestOwner, SharedOnComplete, Metadata = GetMetadata(InAsset)](TSharedPtr<FJsonObject> GraphJson) mutable
	{
		// Re-enter a barrier on this thread: scheduling further work on RequestOwner
		// from inside OnRequestComplete asserts unless a barrier is in scope, and the
		// caller's barrier has already destructed by the time we hop here.
		DerivedData::FRequestBarrier WorkerBarrier(RequestOwner);

		if (!GraphJson.IsValid() || GraphJson->Values.Num() == 0)
		{
			UE_LOG(LogSemanticSearch, Warning, TEXT("Slow path: Graph asset processor failed to produce graph JSON for asset %s"), *InAsset->GetObjectPathString());
			(*SharedOnComplete)(false, FCaptionRequest(), FString(TEXT("Graph produced no structural JSON")), EAssetIndexFailureReason::PreProcessor);
			return;
		}

		FString JsonString;
		TSharedRef<TJsonWriter<TCHAR>> Writer = TJsonWriterFactory<TCHAR>::Create(&JsonString);
		if (!FJsonSerializer::Serialize(GraphJson.ToSharedRef(), Writer))
		{
			UE_LOG(LogSemanticSearch, Warning, TEXT("Slow path:Graph asset processor failed to serialize graph JSON for asset %s"), *InAsset->GetObjectPathString());
			(*SharedOnComplete)(false, FCaptionRequest(), FString(TEXT("Failed to serialize graph JSON")), EAssetIndexFailureReason::PreProcessor);
			return;
		}

		FTCHARToUTF8 Utf8(*JsonString);
		FAssetMedia Media;
		Media.MimeType = TEXT("application/json");
		Media.Data.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());

		FCaptionRequest CaptionRequest;
		CaptionRequest.AssetPath = InAsset->GetObjectPathString();
		CaptionRequest.AssetType = InAsset->AssetClassPath.ToString();
		CaptionRequest.Metadata = MoveTemp(Metadata);
		CaptionRequest.AssetMedia.Add(MoveTemp(Media));

		(*SharedOnComplete)(true, MoveTemp(CaptionRequest), FString(), EAssetIndexFailureReason::None);
	};

	auto SnapshotOnGameThread = [this, InAsset, SharedOnComplete, Continuation = MoveTemp(BuildOnWorker)]() mutable
	{
		FString PreLoadError;
		if (!CanLoadAsset(*InAsset, PreLoadError))
		{
			UE_LOG(LogSemanticSearch, Log, TEXT("SlowPath (Graph asset): skipping %s — %s"),
				*InAsset->GetObjectPathString(), *PreLoadError);
			(*SharedOnComplete)(false, FCaptionRequest(),
				PreLoadError.IsEmpty() ? FString(TEXT("Slow path: Graph asset rejected by pre-load check")) : MoveTemp(PreLoadError),
				EAssetIndexFailureReason::PreProcessor);
			return;
		}

		TSharedPtr<FJsonObject> GraphJson = GetGraphJson(InAsset);

		AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask,
			[Continuation = MoveTemp(Continuation), GraphJson = MoveTemp(GraphJson)]() mutable
			{
				Continuation(MoveTemp(GraphJson));
			});
	};

	if (IsInGameThread())
	{
		SnapshotOnGameThread();
	}
	else
	{
		AsyncTask(ENamedThreads::GameThread, MoveTemp(SnapshotOnGameThread));
	}
}

}
