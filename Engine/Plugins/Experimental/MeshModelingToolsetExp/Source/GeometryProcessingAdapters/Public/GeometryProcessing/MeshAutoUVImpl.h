// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GeometryProcessingInterfaces/MeshAutoUV.h"

#define UE_API GEOMETRYPROCESSINGADAPTERS_API


namespace UE
{
namespace Geometry
{

/**
 * Implementation of IGeometryProcessing_MeshAutoUV
 */
class FMeshAutoUVImpl : public IGeometryProcessing_MeshAutoUV
{
public:
	UE_API virtual FOptions ConstructDefaultOptions() override;

	UE_API virtual void GenerateUVs(FMeshDescription& InOutMesh, const FOptions& Options, FResults& ResultsOut) override;
};


}
}

#undef UE_API
