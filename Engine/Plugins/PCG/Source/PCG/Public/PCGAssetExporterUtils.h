// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGAssetExporter.h"
#include "PCGContext.h"

#include "AssetRegistry/AssetData.h"

#include "PCGAssetExporterUtils.generated.h"

#define UE_API PCG_API

/** Context for nodes that create assets and may open modal save or checkout dialogs. */
struct FPCGAssetExportContext : public FPCGContext
{
	/** Runs ExportFunction outside world ticking in the editor. Returns false while queued or if the export needs another tick; commandlets execute inline. */
	UE_API bool ExecuteExport(bool (*ExportFunction)(FPCGContext*));

private:
	bool bExportQueued = false;
	bool bExportComplete = false;
};

/**
* Asset export utils - will work only in editor builds. 
* CreateAsset returns null if export or a requested disk save fails, is declined or is cancelled.
* A failed disk save can leave the exported asset in memory; the save operation reports its diagnostics separately.
*/
UCLASS(MinimalAPI)
class UPCGAssetExporterUtils : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Exports an asset from the given exporter. When calling this function, the exporter should be able to create its own data and as such needs prior information (world, etc.) before calling this method. */
	UFUNCTION(BlueprintCallable, Category = "PCG|IO")
	static UE_API UPackage* CreateAsset(UPCGAssetExporter* Exporter, FPCGAssetExporterParameters Parameters = FPCGAssetExporterParameters());

	/** Updates assets based on their embedded exporter & metadata. */
	UFUNCTION(BlueprintCallable, Category = "PCG|IO")
	static UE_API void UpdateAssets(const TArray<FAssetData>& PCGAssets, FPCGAssetExporterParameters Parameters = FPCGAssetExporterParameters());

	// Native API equivalent
	static UE_API UPackage* CreateAsset(UPCGAssetExporter* Exporter, const FPCGAssetExporterParameters& Parameters, FPCGContext* InOptionalContext);
	static UE_API void UpdateAssets(const TArray<FAssetData>& PCGAssets, const FPCGAssetExporterParameters& Parameters, FPCGContext* InOptionalContext);

	// Generic equivalent
	static UE_API UPackage* CreateAsset(const UClass* AssetClass, const FPCGAssetExporterParameters& Parameters,  TFunctionRef<bool(const FString& PackagePath, UObject* Asset)> ExportFunc, FPCGContext* InOptionalContext);

	template <typename T>
	static UPackage* CreateAsset(const FPCGAssetExporterParameters& Parameters,  TFunctionRef<bool(const FString& PackagePath, UObject* Asset)> ExportFunc, FPCGContext* InOptionalContext)
	{
		static_assert(std::is_base_of_v<UObject, T>, "T needs to be a UObject");
		return CreateAsset(T::StaticClass(), Parameters, std::move(ExportFunc), InOptionalContext);
	}
};

#undef UE_API
