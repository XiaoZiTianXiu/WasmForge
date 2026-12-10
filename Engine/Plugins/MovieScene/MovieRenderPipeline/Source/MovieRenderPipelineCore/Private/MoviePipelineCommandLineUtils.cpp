// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelineCommandLineUtils.h"

#include "Graph/MovieGraphConfig.h"
#include "Misc/PackageName.h"
#include "MoviePipelineBlueprintLibrary.h"
#include "MoviePipelinePrimaryConfig.h"
#include "MoviePipelineQueue.h"
#include "MoviePipelineUtils.h"
#include "MovieRenderPipelineCoreModule.h"
#include "UObject/SoftObjectPath.h"

uint8 MoviePipeline::CommandLine::CreateQueueFromConfigArgument(const FString& InConfigAssetPath, const FString& InSequenceAssetPath, UMoviePipelineQueue*& OutQueue)
{
	OutQueue = nullptr;

	if (InConfigAssetPath.EndsWith(FPackageName::GetTextAssetPackageExtension()))
	{
		OutQueue = UMoviePipelineBlueprintLibrary::LoadManifestFileFromString(InConfigAssetPath);
		if (!OutQueue)
		{
			UE_LOGF(LogMovieRenderPipeline, Error, "Could not parse text asset package: %ls", *InConfigAssetPath);
			return MoviePipelineErrorCodes::NoConfig;
		}

		return MoviePipelineErrorCodes::Success;
	}

	// Convert it to a soft object path and use that load to ensure it follows redirectors, etc.
	UObject* ConfigAsset = FSoftObjectPath(InConfigAssetPath).TryLoad();
	if (!ConfigAsset)
	{
		UE_LOGF(LogMovieRenderPipeline, Error, "Failed to find Pipeline Configuration asset to render. Please note that the /Content/ part of the on-disk structure should be omitted. Looked for: %ls", *InConfigAssetPath);
		return MoviePipelineErrorCodes::NoConfig;
	}

	if (UMoviePipelineQueue* AssetAsQueue = Cast<UMoviePipelineQueue>(ConfigAsset))
	{
		OutQueue = AssetAsQueue;
		return MoviePipelineErrorCodes::Success;
	}

	UMoviePipelinePrimaryConfig* AssetAsPrimaryConfig = Cast<UMoviePipelinePrimaryConfig>(ConfigAsset);
	UMovieGraphConfig* AssetAsGraphConfig = Cast<UMovieGraphConfig>(ConfigAsset);
	if (!AssetAsPrimaryConfig && !AssetAsGraphConfig)
	{
		UE_LOGF(LogMovieRenderPipeline, Error, "Pipeline Configuration asset '%ls' is a %ls, which cannot be rendered. Specify a Movie Pipeline Queue, Movie Pipeline Primary Config, or Movie Graph Config asset, or a .utxt manifest file.",
			*InConfigAssetPath, *ConfigAsset->GetClass()->GetName());
		return MoviePipelineErrorCodes::NoConfig;
	}

	UMoviePipelineQueue* NewQueue = NewObject<UMoviePipelineQueue>();
	UMoviePipelineExecutorJob* NewJob = NewQueue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass()); // Only the default job type is supported right now.
	NewJob->Sequence = FSoftObjectPath(InSequenceAssetPath);
	if (AssetAsGraphConfig)
	{
		NewJob->SetGraphPreset(AssetAsGraphConfig);
	}
	else
	{
		NewJob->SetConfiguration(AssetAsPrimaryConfig);
	}

	if (UWorld* CurrentWorld = MoviePipeline::FindCurrentWorld())
	{
		NewJob->Map = FSoftObjectPath(CurrentWorld);
	}

	OutQueue = NewQueue;
	return MoviePipelineErrorCodes::Success;
}
