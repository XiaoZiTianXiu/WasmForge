// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

struct FManagedArrayCollection;

namespace UE::Geometry
{
	class FDynamicMesh3;
	template<class T> class TMeshAABBTree3;
	using FDynamicMeshAABBTree3 = TMeshAABBTree3<FDynamicMesh3>;
}

namespace PV::DynamicMeshHelper
{
	using FFindMeshElemsResult = TArray<int32, TInlineAllocator<4>>;

	FFindMeshElemsResult GetUniqueVertexIndices(const UE::Geometry::FDynamicMesh3& DynamicMesh, const TArray<int32>& TriangleIds);

	FFindMeshElemsResult GetVertexNeighbours(const UE::Geometry::FDynamicMesh3& DynamicMesh, int32 VertexID);

	FFindMeshElemsResult FindVerticesInRadius(const UE::Geometry::FDynamicMeshAABBTree3& DynamicMeshAABBTree, const FVector& Pos, float Radius);

	FFindMeshElemsResult FindTrianglesInRadius(const UE::Geometry::FDynamicMeshAABBTree3& DynamicMeshAABBTree, const FVector& Pos, float Radius);

	FFindMeshElemsResult FindTrianglesInRadius(
		const UE::Geometry::FDynamicMeshAABBTree3& DynamicMeshAABBTree,
		const FVector& Pos,
		float Radius,
		TFunctionRef<float(int32)> GetVertexScale);

	FFindMeshElemsResult FindTrianglesInRadius(
		const UE::Geometry::FDynamicMeshAABBTree3& DynamicMeshAABBTree,
		const FVector& Pos,
		float Radius,
		TFunctionRef<float(int32)> GetVertexScale,
		float GlobalMaxVertexScale);
};