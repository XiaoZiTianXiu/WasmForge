// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "InterchangeManager.h"

class FQuixelGltfImporter
{
private:
	static void SetupGlobalFoliageActor(const FString& ImportPath);

	static TArray<FSoftObjectPath> GetPipelinesForSourceData(const UInterchangeSourceData* InSourceData);
	static void GeneratePipelines(const TArray<FSoftObjectPath>& OriginalPipelines, TArray<UInterchangePipelineBase*>& GeneratedPipelines);
	static class UInterchangeGenericAssetsPipeline* GetGenericAssetPipeline(const TArray<UInterchangePipelineBase*>& GeneratedPipelines);
	static class UInterchangeMegascansPipeline* GetMegascanPipeline(const TArray<UInterchangePipelineBase*>& GeneratedPipelines);

public:
	static void ImportGltfDecalAsset(const FString& SourcePath, const FString& DestinationPath, TFunction<void(const TArray<UObject*>&)> OnDone);
	static void ImportGltfImperfectionAsset(const FString& SourcePath, const FString& DestinationPath, TFunction<void(const TArray<UObject*>&)> OnDone);
	static void ImportGltfSurfaceAsset(const FString& SourcePath, const FString& DestinationPath, TFunction<void(const TArray<UObject*>&)> OnDone);
	static void ImportGltfPlantAsset(const FString& SourcePath, const FString& DestinationPath, const bool bBuildNanite, TFunction<void(const TArray<UObject*>&)> OnDone);
	static void ImportGltf3DAsset(const FString& SourcePath, const FString& DestinationPath, TFunction<void(const TArray<UObject*>&)> OnDone);
};
