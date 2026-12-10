// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InterchangePipelineBase.h"

#include "DynamicWindUSDImport.generated.h"

namespace DynamicWind::USD
{

/**
 * Registers schema handlers and Interchange interfaces for automatic import of DynamicWindSkeletalData
 * from USD files.
 */
void InitializeUSDImport();
void ShutdownUSDImport();

} // namespace DynamicWind::USD


/**
 * Hooks post-import of skeletal meshes to create and apply DynamicWindSkeletalData to the mesh user data, from the
 * DynamicWind data the USD schema handler translated.
 *
 * On reimport, the data is updated from the source, or removed if the source no longer has any and the existing data
 * came from a previous USD import. Data applied some other way (e.g. from a JSON file) is left alone.
 *
 * Interchange reimports run the pipelines stored with the asset rather than the project's current pipeline stack, so
 * this only takes effect for meshes imported while this pipeline was in the stack. Meshes imported before that, with a
 * custom stack, with OverridePipelines, or with the legacy USD importer, must be imported again (not reimported) to
 * pick up DynamicWind data from USD.
 */
UCLASS()
class UDynamicWindSkeletalMeshInterchangePipeline : public UInterchangePipelineBase
{
	GENERATED_BODY()

protected:
	virtual void ExecutePostImportPipeline(
		const UInterchangeBaseNodeContainer* BaseNodeContainer,
		const FString& NodeKey,
		UObject* CreatedAsset,
		bool bIsAReimport) override;
};
