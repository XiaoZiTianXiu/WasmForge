// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "Params/PVImportStaticMeshParams.h"
#include "GeometryCollection/ManagedArrayCollection.h"

class UStaticMesh;

namespace PV::StaticMeshImport
{
	enum class EImportResult
	{
		Success,
		InvalidSourceMesh,
		InvalidOutputPath,
		InvalidMeshData,
		MeshNotReady,
		InvalidMaterialFilter,
		FailedToGenerateGrowthData
	};

	EImportResult ImportGrowthDataFromStaticMesh(const FPVImportStaticMeshParams& InParams, const FPVImportStaticMeshDebugParams& InDebugParams, FPVImportStaticMeshOutput& Output);
};
