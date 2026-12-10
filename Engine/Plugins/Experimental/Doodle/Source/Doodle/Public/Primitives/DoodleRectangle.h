// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "DoodleBrushStyle.h"
#include "DoodlePrimitive.h"
#include "DoodleSceneTransform.h"
#include "Math/Vector2D.h"
#include "DoodleRectangle.generated.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

/** Mirrors the composition of a rectangle in FDoodleRectangles. Only used when adding rectangles */
struct FRectangle
{
	/** Top left point of the rectangle in local view box space */
	FVector2f Point = FVector2f::ZeroVector;

	/** Size of the rectangle in local view box space */
	FVector2f Size = FVector2f::ZeroVector;

	/** Fill opacity of the rectangle. If zero or negative, no fill will be applied. */
	float FillOpacity = 0.f;

	/** Brush style (size, color, etc.) of the rectangle */
	FBrushStyle BrushStyle;

	/** Common data of the primitive */
	FPrimitiveDesc Desc;

	/** Scene transform of the primitive, applied to its geometry rather than baked into it */
	FPrimitiveSceneTransform SceneTransform;
};

/**
 * Struct of arrays of rectangle data.
 * Each array (including the arrays in BrushStyles, Descs and SceneTransforms) have the same number of elements,
 * where a rectangle is composed by an entry at a given index of each array.
 */
USTRUCT()
struct FDoodleRectangles
#if CPP
	: public TBrushStylesProvider<FDoodleRectangles>
	, public TPrimitiveDescsProvider<FDoodleRectangles>
	, public TSceneTransformsProvider<FDoodleRectangles>
#endif
{
	GENERATED_BODY()

	/** Adds a rectangle with the given parameters. Returns the index to the added primitive */
	UE_API int32 AddRectangle(FRectangle InRectangle);

	/** Adds rectangles with the given parameters. Returns the index to the first added primitive, or INDEX_NONE if called with an empty array. */
	UE_API int32 AddRectangles(TConstArrayView<FRectangle> InRectangles);

	UE_API void Append(FDoodleRectangles&& InOther);
	UE_API void Remove(TConstArrayView<int32> InIndices);

	/** Returns the number of bytes allocated by the arrays of the rectangles */
	UE_API SIZE_T GetAllocatedSize() const;

	int32 Num() const
	{
		return Points.Num();
	}

	TConstArrayView<FVector2f> GetPoints() const
	{
		return Points;
	}
	TArrayView<FVector2f> GetPointsMutable()
	{
		return Points;
	}

	TConstArrayView<FVector2f> GetSizes() const
	{
		return Sizes;
	}
	TArrayView<FVector2f> GetSizesMutable()
	{
		return Sizes;
	}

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

	/** Top left points of the rectangles in local view box space */
	UPROPERTY()
	TArray<FVector2f> Points;

	/** Sizes of the rectangles in local view box space */
	UPROPERTY()
	TArray<FVector2f> Sizes;

	/** Fill opacities of the rectangles. 0 or negative opacity disables fill. */
	UPROPERTY()
	TArray<float> FillOpacities;

	/** Brush styles (size, color, etc.) of the rectangles */
	UPROPERTY()
	FDoodleBrushStyles BrushStyles;

	/** Core data of the primitives */
	UPROPERTY()
	FDoodlePrimitiveDescs Descs;

	/** Scene transform data of the primitives */
	UPROPERTY()
	FDoodleSceneTransforms SceneTransforms;

	friend TBrushStylesProvider<FDoodleRectangles>;
	friend TPrimitiveDescsProvider<FDoodleRectangles>;
	friend TSceneTransformsProvider<FDoodleRectangles>;
};

} // UE::Doodle

#undef UE_API
