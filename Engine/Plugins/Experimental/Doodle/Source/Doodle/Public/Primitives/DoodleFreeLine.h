// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "DoodleBrushStyle.h"
#include "DoodlePrimitive.h"
#include "DoodleSceneTransform.h"
#include "DoodleStroke.h"
#include "Math/Vector2D.h"
#include "UObject/StructOpsTypeTraits.h"
#include "DoodleFreeLine.generated.h"

#define UE_API DOODLE_API

class FArchive;

namespace UE::Doodle
{

/** Mirrors the composition of a free line in FDoodleFreeLines. Only used when adding. */
struct FFreeLine
{
	/** Stroke data of the free line */
	FStroke Stroke;

	/** Brush style (size, color, etc.) of the free line */
	FBrushStyle BrushStyle;

	/** Common data of the primitive */
	FPrimitiveDesc Desc;

	/** Scene transform of the primitive, applied to its geometry rather than baked into it */
	FPrimitiveSceneTransform SceneTransform;
};

/**
 * Struct of arrays of free line data.
 * Each array (including the arrays in Strokes, BrushStyles, Descs and SceneTransforms) except the points and stroke scales has the same number of elements,
 * where a line is composed by an entry at a given index of each array.
 */
USTRUCT()
struct FDoodleFreeLines
#if CPP
	: public TStrokesProvider<FDoodleFreeLines>
	, public TBrushStylesProvider<FDoodleFreeLines>
	, public TPrimitiveDescsProvider<FDoodleFreeLines>
	, public TSceneTransformsProvider<FDoodleFreeLines>
#endif
{
	GENERATED_BODY()

	int32 Num() const
	{
		return GetStrokes().Num();
	}

	/** Adds a free line with the given parameters. Returns the index to the added primitive */
	UE_API int32 AddFreeLine(FFreeLine InFreeLine);

	/** Adds free lines with the given parameters. Returns the index to the first added primitive, or INDEX_NONE if called with an empty array. */
	UE_API int32 AddFreeLines(const TArray<FFreeLine>& InFreeLines);

	/** Adds free lines with the given parameters. Returns the index to the first added primitive, or INDEX_NONE if called with an empty array. */
	UE_API int32 AddFreeLines(TArray<FFreeLine>&& InFreeLines);

	UE_API void Append(FDoodleFreeLines&& InOther);
	UE_API void Remove(TConstArrayView<int32> InIndices);

	/** Returns the number of bytes allocated by the arrays of the free lines */
	UE_API SIZE_T GetAllocatedSize() const;

	UE_API void PostSerialize(const FArchive& Ar);

protected:
	bool EnsureValidNum() const;
	void Empty();

	/** Points and stroke scales of the lines */
	UPROPERTY()
	FDoodleStrokes Strokes;

	/** Brush styles (size, color, etc.) of the lines */
	UPROPERTY()
	FDoodleBrushStyles BrushStyles;

	/** Core data of the primitives */
	UPROPERTY()
	FDoodlePrimitiveDescs Descs;

	/** Scene transform data of the primitives */
	UPROPERTY()
	FDoodleSceneTransforms SceneTransforms;

	/** Point ranges of the lines, moved into 'Strokes' by PostSerialize */
	UPROPERTY()
	TArray<int32> PointRanges_DEPRECATED;

	/** Points of the lines, moved into 'Strokes' by PostSerialize */
	UPROPERTY()
	TArray<FVector2f> Points_DEPRECATED;

	friend TStrokesProvider<FDoodleFreeLines>;
	friend TBrushStylesProvider<FDoodleFreeLines>;
	friend TPrimitiveDescsProvider<FDoodleFreeLines>;
	friend TSceneTransformsProvider<FDoodleFreeLines>;
};

} // UE::Doodle

template<>
struct TStructOpsTypeTraits<UE::Doodle::FDoodleFreeLines> : public TStructOpsTypeTraitsBase2<UE::Doodle::FDoodleFreeLines>
{
	enum
	{
		WithPostSerialize = true,
	};
};

#undef UE_API
