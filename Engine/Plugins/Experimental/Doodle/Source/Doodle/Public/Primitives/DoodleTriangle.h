// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "DoodleBrushStyle.h"
#include "DoodlePrimitive.h"
#include "DoodleSceneTransform.h"
#include "Math/Vector2D.h"
#include "DoodleTriangle.generated.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

/** Mirrors the composition of a triangle in FDoodleTriangles. Only used when adding triangles */
struct FTriangle
{
	/** Triangle in local view box space */
	FVector2f Points[3] = {};

	/** Fill opacity of the triangle. If zero or negative, no fill will be applied. */
	float FillOpacity = 0.f;

	/** Brush style (size, color, etc.) of the triangle */
	FBrushStyle BrushStyle;

	/** Common data of the primitive */
	FPrimitiveDesc Desc;

	/** Scene transform of the primitive, applied to its geometry rather than baked into it */
	FPrimitiveSceneTransform SceneTransform;
};

/**
 * Struct of arrays of triangle data.
 * Each array (including the arrays in BrushStyles, Descs and SceneTransforms) except 'Points' have the same number of elements,
 * where a triangle is composed by an entry at a given index of each array.
 * 'Points' will contain all the points of all triangles (group of 3 points).
 */
USTRUCT()
struct FDoodleTriangles
#if CPP
	: public TBrushStylesProvider<FDoodleTriangles>
	, public TPrimitiveDescsProvider<FDoodleTriangles>
	, public TSceneTransformsProvider<FDoodleTriangles>
#endif
{
	GENERATED_BODY()

	/** Adds a triangle with the given parameters. Returns the index to the added primitive */
	UE_API int32 AddTriangle(FTriangle InTriangle);

	/** Adds triangles with the given parameters. Returns the index to the first added primitive, or INDEX_NONE if called with an empty array. */
	UE_API int32 AddTriangles(TConstArrayView<FTriangle> InTriangles);

	UE_API void Append(FDoodleTriangles&& InOther);
	UE_API void Remove(TConstArrayView<int32> InIndices);

	/** Returns the number of bytes allocated by the arrays of the triangles */
	UE_API SIZE_T GetAllocatedSize() const;

	int32 Num() const
	{
		return Descs.Num();
	}

	TConstArrayView<FVector2f> GetAllPoints() const
	{
		return Points;
	}
	TArrayView<FVector2f> GetAllPointsMutable()
	{
		return Points;
	}

	/** Returns a view over the 3 points that compose the triangle at the given index, or an empty view (with ensure) if out of range */
	UE_API TConstArrayView<FVector2f> GetPoints(int32 InIndex) const;
	UE_API TArrayView<FVector2f> GetPointsMutable(int32 InIndex);

	TConstArrayView<float> GetFillOpacities() const
	{
		return FillOpacities;
	}
	TArrayView<float> GetFillOpacitiesMutable()
	{
		return FillOpacities;
	}

private:
	bool EnsureValidNum() const;
	void Empty();

	/** Points in local view box space. For a Triangle N, the points that compose it are Points[3*N], Points[3*N+1] and Points[3*N+2] */
	UPROPERTY()
	TArray<FVector2f> Points;

	/** Fill opacities of the triangles. 0 or negative opacity disables fill. */
	UPROPERTY()
	TArray<float> FillOpacities;

	/** Brush styles (size, color, etc.) of the triangles */
	UPROPERTY()
	FDoodleBrushStyles BrushStyles;

	/** Core data of the primitives */
	UPROPERTY()
	FDoodlePrimitiveDescs Descs;

	/** Scene transform data of the primitives */
	UPROPERTY()
	FDoodleSceneTransforms SceneTransforms;

	friend TBrushStylesProvider<FDoodleTriangles>;
	friend TPrimitiveDescsProvider<FDoodleTriangles>;
	friend TSceneTransformsProvider<FDoodleTriangles>;
};

} // UE::Doodle

#undef UE_API
