// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "MeshOps/UnrealCanvasMeshData.h"

namespace UE::UnrealCanvasBridge::MeshOps
{
	/** Whether a preview draws lists of this kind, held this way: points, paths, polygons and transforms. */
	bool IsDrawnData(const FMeshDataParam& Param);

	/** A list to draw, and how its op's parameter holds it: a path's points are joined, a point set's are not. */
	struct FPreviewList
	{
		const FMeshDataValue* Value = nullptr;
		FMeshDataParam Param;
	};

	/** A drawing of lists (BuildDataPreview). */
	struct FDataPreview
	{
		UE::Geometry::FDynamicMesh3 Mesh;
		/** The color of each material ID of Mesh. */
		TArray<FLinearColor> Colors;
		/** How much of the lists it leaves out, and why. */
		TArray<FString> Warnings;
		/** It was flat and turned to face the front (+Y). */
		bool bTurned = false;
	};

	/**
	 * A mesh that draws Lists, for a client to show in a mesh viewer: each point
	 * a small marker, each path a thin tube, each polygon filled on both sides
	 * and outlined, each transform three short axes (X red, Y green, Z blue). 2D
	 * points lie in the XY plane, and a flat drawing is turned to face the front
	 * (+Y), its first axis to the right and its second up, so a viewer framing
	 * from the front does not see it edge on. Sizes follow the bounds of what is
	 * drawn. Each list has a color of its own. Long lists are drawn in part
	 * (every Nth point or ring), which Warnings says. Points that are not finite
	 * or are past MaxDataMagnitude are left out. False when Lists has nothing to
	 * draw. Any thread.
	 */
	bool BuildDataPreview(TConstArrayView<FPreviewList> Lists, FDataPreview& Out);
}
