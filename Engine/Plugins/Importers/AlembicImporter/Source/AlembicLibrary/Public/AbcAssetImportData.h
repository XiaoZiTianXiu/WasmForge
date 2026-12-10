// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "EditorFramework/AssetImportData.h"
#include "AbcImportSettings.h"
#include "AbcAssetImportData.generated.h"

/**
* Base class for import data and options used when importing any asset from Alembic
*/
UCLASS(MinimalAPI)
class UAbcAssetImportData : public UAssetImportData
{
	GENERATED_UCLASS_BODY()
public:
	UPROPERTY()
	TArray<FString> TrackNames;

	UPROPERTY()
	FAbcSamplingSettings SamplingSettings;

	UPROPERTY()
	FAbcNormalGenerationSettings NormalGenerationSettings;

	UPROPERTY()
	FAbcMaterialSettings MaterialSettings;

	UPROPERTY()
	FAbcCompressionSettings CompressionSettings;

	UPROPERTY()
	FAbcStaticMeshSettings StaticMeshSettings;

	UPROPERTY()
	FAbcGeometryCacheSettings GeometryCacheSettings;

	UPROPERTY()
	FAbcConversionSettings ConversionSettings;
};
