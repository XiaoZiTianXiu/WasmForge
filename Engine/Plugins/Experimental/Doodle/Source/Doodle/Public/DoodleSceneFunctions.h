// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/ContainersFwd.h"
#include "HAL/Platform.h"
#include "Math/MathFwd.h"
#include "Misc/Guid.h"
#include "Templates/FunctionFwd.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

struct FDoodleBrushStyles;
struct FDoodlePrimitiveDescs;
struct FDoodleScene;
struct FDoodleSceneTransforms;
struct FErasePath;
struct FEraserStyle;

/** Indices of primitives in a scene, grouped by the primitive containers of the scene. */
struct FScenePrimitiveIndices
{
	/** Returns the indices of the primitives of the scene matching the given ids. */
	static UE_API FScenePrimitiveIndices Find(const FDoodleScene& InScene, const TSet<FGuid>& InPrimitiveIds);

	FGuid GetGeometryChangeId() const
	{
		return GeometryChangeId;
	}

	TConstArrayView<int32> GetRanges() const
	{
		return Ranges;
	}

	TConstArrayView<int32> GetIndices() const
	{
		return Indices;
	}

private:
	/** Geometry change id of the scene the indices were found in */
	FGuid GeometryChangeId;

	/**
	 * Start of each primitive container's indices in Indices, in the order ForEachPrimitiveDescs visits the containers.
	 * The indices of the container at N are in the range [ Ranges[N], Ranges[N+1] ), and those of the last container end at the end of Indices.
	 */
	TArray<int32> Ranges;

	/** Indices of the primitives in their containers, in ascending order within each container */
	TArray<int32> Indices;
};

/** Returns the total number of primitives across all primitive containers of the scene. */
UE_API int32 GetPrimitiveCount(const FDoodleScene& InScene);

/**
 * Appends other scene primitive data into the target scene.
 * @remark this does not transform the points between view box spaces. This would need to be done separately.
 * @return true if the operation was carried out
 */
UE_API bool AppendPrimitives(FDoodleScene& InOutTargetScene, FDoodleScene&& InOtherScene);

/** 
 * Removes all the primitives matching the given ids.
 * Returns true if any primitive was removed.
 */
UE_API bool RemovePrimitives(FDoodleScene& InOutTargetScene, const TSet<FGuid>& InPrimitiveIds);

/**
 * Offsets the scene transforms of the primitives at the given indices.
 * The offset should be in the view box space of the scene.
 * Returns true if any primitive's scene transform was changed.
 * Indices found in a scene with another geometry change id offset nothing.
 */
UE_API bool OffsetPrimitives(FDoodleScene& InOutTargetScene, const FScenePrimitiveIndices& InIndices, FVector2f InOffset);

/**
 * Erases the area along each path from its primitive, with the eraser of the given id and style. The paths are in the view box space of the scene.
 * Paths of primitives the scene doesn't have are skipped. The erased area moves with each primitive.
 * Returns true if the scene changed.
 */
UE_API bool ErasePrimitives(FDoodleScene& InOutTargetScene, const FGuid& InEraserId, TConstArrayView<FErasePath> InPaths, const FEraserStyle& InStyle);

/** Resets all primitives of the scene, preserving its view box. */
UE_API void ResetPrimitives(FDoodleScene& InOutScene);

/** Visits the primitive descs of each primitive container structure of the scene. */
UE_API void ForEachPrimitiveDescs(const FDoodleScene& InScene, TFunctionRef<void(const FDoodlePrimitiveDescs&)> InFunc);

/** Visits the brush styles of each primitive container structure of the scene. */
UE_API void ForEachBrushStyles(const FDoodleScene& InScene, TFunctionRef<void(const FDoodleBrushStyles&)> InFunc);

/** Visits the brush styles of each primitive container structure of the scene. Requires target and source to have the same geometry change id. */
UE_API void ForEachBrushStyles(FDoodleScene& OutTarget, const FDoodleScene& InSource, TFunctionRef<void(FDoodleBrushStyles&, const FDoodleBrushStyles&)> InFunc);

/** Visits the scene transforms of each primitive container structure of the scene. */
UE_API void ForEachSceneTransforms(const FDoodleScene& InScene, TFunctionRef<void(const FDoodleSceneTransforms&)> InFunc);

/** Visits the scene transforms of each primitive container structure of the scene, in the order ForEachPrimitiveDescs visits the containers. */
void ForEachSceneTransforms(FDoodleScene& InOutScene, TFunctionRef<void(FDoodleSceneTransforms&)> InFunc);

/** Visits the scene transforms of each primitive container structure of the scene. Requires target and source to have the same geometry change id. */
UE_API void ForEachSceneTransforms(FDoodleScene& OutTarget, const FDoodleScene& InSource, TFunctionRef<void(FDoodleSceneTransforms&, const FDoodleSceneTransforms&)> InFunc);

/**
 * Transforms the points in a source scene to a target with the given transform functor. Requires target and source to have the same geometry change id.
 * The functor gets each array of points of the scene whole, with the target points first. Both arrays have the same number of points.
 */
UE_API void TransformScenePoints(FDoodleScene& OutTarget, const FDoodleScene& InSource, TFunctionRef<void(TArrayView<FVector2f>, TConstArrayView<FVector2f>)> InTransform);

/** Transforms the vectors in a source scene to a target with the given transform functor. Requires target and source to have the same geometry change id. */
UE_API void TransformSceneVectors(FDoodleScene& OutTarget, const FDoodleScene& InSource, TFunctionRef<void(FVector2f&, FVector2f)> InTransform);

} // UE::Doodle

#undef UE_API
