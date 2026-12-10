// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"
#include "GeometryCollection/ManagedArray.h"

class USkeletalMesh;
class FFleshCollection;
class UStaticMesh;

namespace ChaosFlesh 
{
	CHAOSFLESHENGINE_API FString GetMeshId(const USkeletalMesh* SkeletalMesh, const bool bUseImportModel);

	CHAOSFLESHENGINE_API FString GetMeshId(const UStaticMesh* StaticMesh);

	void BoundSurfacePositions(
		const FString& MeshId,
		const FFleshCollection* FleshCollection,
		const TManagedArray<FVector3f>* RestVertices,
		const TManagedArray<FVector3f>* SimulatedVertices,
		TArray<FVector3f>& OutPositions);

	CHAOSFLESHENGINE_API void BoundSurfacePositions(
		const USkeletalMesh* SkeletalMesh,
		const FFleshCollection* FleshCollection,
		const TManagedArray<FVector3f>* RestVertices,
		const TManagedArray<FVector3f>* SimulatedVertices,
		TArray<FVector3f>& OutPositions);

	CHAOSFLESHENGINE_API void BoundSurfacePositions(
		const UStaticMesh* StaticMesh,
		const FFleshCollection* FleshCollection,
		const TManagedArray<FVector3f>* RestVertices,
		const TManagedArray<FVector3f>* SimulatedVertices,
		TArray<FVector3f>& OutPositions);
}
