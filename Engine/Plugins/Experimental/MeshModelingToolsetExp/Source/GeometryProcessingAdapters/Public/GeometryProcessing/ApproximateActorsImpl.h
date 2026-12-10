// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GeometryProcessingInterfaces/ApproximateActors.h"

#define UE_API GEOMETRYPROCESSINGADAPTERS_API

class UMaterialInterface;

namespace UE
{
namespace Geometry
{

class FDynamicMesh3;

/**
 * Implementation of IGeometryProcessing_ApproximateActors
 */
class FApproximateActorsImpl : public IGeometryProcessing_ApproximateActors
{
public:
	UE_API virtual FOptions ConstructOptions(const FMeshApproximationSettings& MeshApproximationSettings) override;

	UE_API virtual void ApproximateActors(const FInput& Input, const FOptions& Options, FResults& ResultsOut) override;
	


protected:

	UE_API virtual void GenerateApproximationForActorSet(const FInput& Input, const FOptions& Options, FResults& ResultsOut);

	UE_API virtual UStaticMesh* EmitGeneratedMeshAsset(
		const FOptions& Options,
		FResults& ResultsOut,
		FDynamicMesh3* FinalMesh,
		UMaterialInterface* Material = nullptr,
		FDynamicMesh3* DebugMesh = nullptr);
};


}
}

#undef UE_API
