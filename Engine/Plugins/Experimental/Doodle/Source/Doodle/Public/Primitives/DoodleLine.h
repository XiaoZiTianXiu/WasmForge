// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "DoodleBrushStyle.h"
#include "DoodlePrimitive.h"
#include "DoodleSceneTransform.h"
#include "Math/Vector2D.h"
#include "UObject/StructOpsTypeTraits.h"
#include "DoodleLine.generated.h"

#define UE_API DOODLE_API

class FArchive;

namespace UE::Doodle
{

/** Mirrors the composition of a straight line in FDoodleLines. Only used when adding. */
struct FLine
{
	/** Start point of the line */
	FVector2f Start = FVector2f::ZeroVector;

	/** End point of the line */
	FVector2f End = FVector2f::ZeroVector;

	/** Brush style (size, color, etc.) of the line */
	FBrushStyle BrushStyle;

	/** Common data of the primitive */
	FPrimitiveDesc Desc;

	/** Scene transform of the primitive, applied to its geometry rather than baked into it */
	FPrimitiveSceneTransform SceneTransform;
};

/**
 * Struct of arrays of straight line data.
 * Each array (including the arrays in FDoodleBrushStyles, FDoodlePrimitiveDescs and FDoodleSceneTransforms) except 'Points' have the same number of elements,
 * where a straight line is composed by an entry at a given index of each array.
 * 'Points' will contain all the points of all lines (group of 2 points).
 */
USTRUCT()
struct FDoodleLines
#if CPP
	: public TBrushStylesProvider<FDoodleLines>
	, public TPrimitiveDescsProvider<FDoodleLines>
	, public TSceneTransformsProvider<FDoodleLines>
#endif
{
	GENERATED_BODY()

	/** Adds a line with the given parameters. Returns the index to the added primitive */
	UE_API int32 AddLine(FLine InLine);

	/** Adds lines with the given parameters. Returns the index to the first added primitive, or INDEX_NONE if called with an empty array. */
	UE_API int32 AddLines(TConstArrayView<FLine> InLines);

	UE_API void Append(FDoodleLines&& InOther);
	UE_API void Remove(TConstArrayView<int32> InIndices);

	/** Returns the number of bytes allocated by the arrays of the lines */
	UE_API SIZE_T GetAllocatedSize() const;

	/** Rebuilds 'Points' from the separate start and end arrays it replaced, for lines saved before the two were merged */
	UE_API void PostSerialize(const FArchive& Ar);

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

	/** Returns a view over the 2 points that compose the line at the given index, or an empty view (with ensure) if out of range */
	UE_API TConstArrayView<FVector2f> GetPoints(int32 InIndex) const;
	UE_API TArrayView<FVector2f> GetPointsMutable(int32 InIndex);

private:
	bool EnsureValidNum() const;
	void Empty();

	/** Points in local view box space. For a Line N, the points that compose it are Points[2*N] (start) and Points[2*N+1] (end) */
	UPROPERTY()
	TArray<FVector2f> Points;

	/** Brush styles (size, color, etc.) of the lines */
	UPROPERTY()
	FDoodleBrushStyles BrushStyles;

	/** Core data of the primitives */
	UPROPERTY()
	FDoodlePrimitiveDescs Descs;

	/** Scene transform data of the primitives */
	UPROPERTY()
	FDoodleSceneTransforms SceneTransforms;

	/** Start points of the lines, folded into 'Points' by PostSerialize */
	UPROPERTY()
	TArray<FVector2f> Starts_DEPRECATED;

	/** End points of the lines, folded into 'Points' by PostSerialize */
	UPROPERTY()
	TArray<FVector2f> Ends_DEPRECATED;

	friend TBrushStylesProvider<FDoodleLines>;
	friend TPrimitiveDescsProvider<FDoodleLines>;
	friend TSceneTransformsProvider<FDoodleLines>;
};

} // UE::Doodle

template<>
struct TStructOpsTypeTraits<UE::Doodle::FDoodleLines> : public TStructOpsTypeTraitsBase2<UE::Doodle::FDoodleLines>
{
	enum
	{
		WithPostSerialize = true,
	};
};

#undef UE_API
