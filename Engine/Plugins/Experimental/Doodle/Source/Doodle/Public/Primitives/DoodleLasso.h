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
#include "DoodleLasso.generated.h"

#define UE_API DOODLE_API

class FArchive;

namespace UE::Doodle
{

/** Mirrors the composition of a lasso in FDoodleLassos. Only used when adding. */
struct FLasso
{
	/** Stroke data of the lasso */
	FStroke Stroke;

	/** Fill opacity of the lasso. If zero or negative, no fill will be applied. */
	float FillOpacity = 0.f;

	/** Brush style (size, color, etc.) of the lasso */
	FBrushStyle BrushStyle;

	/** Common data of the primitive */
	FPrimitiveDesc Desc;

	/** Scene transform of the primitive, applied to its geometry rather than baked into it */
	FPrimitiveSceneTransform SceneTransform;
};

/**
 * Struct of arrays of lasso data.
 * Each array (including the arrays in Strokes, BrushStyles, Descs and SceneTransforms) except the points and stroke scales has the same number of elements,
 * where a lasso is composed by an entry at a given index of each array.
 */
USTRUCT()
struct FDoodleLassos
#if CPP
	: public TStrokesProvider<FDoodleLassos>
	, public TBrushStylesProvider<FDoodleLassos>
	, public TPrimitiveDescsProvider<FDoodleLassos>
	, public TSceneTransformsProvider<FDoodleLassos>
#endif
{
	GENERATED_BODY()

	int32 Num() const
	{
		return GetStrokes().Num();
	}

	TConstArrayView<float> GetFillOpacities() const
	{
		return FillOpacities;
	}
	TArrayView<float> GetFillOpacitiesMutable()
	{
		return FillOpacities;
	}

	/** Adds a lasso with the given parameters. Returns the index to the added primitive */
	UE_API int32 AddLasso(FLasso InLasso);

	/** Adds lassos with the given parameters. Returns the index to the first added primitive, or INDEX_NONE if called with an empty array. */
	UE_API int32 AddLassos(const TArray<FLasso>& InLassos);

	/** Adds lassos with the given parameters. Returns the index to the first added primitive, or INDEX_NONE if called with an empty array. */
	UE_API int32 AddLassos(TArray<FLasso>&& InLassos);

	UE_API void Append(FDoodleLassos&& InOther);
	UE_API void Remove(TConstArrayView<int32> InIndices);

	/** Returns the number of bytes allocated by the arrays of the lassos */
	UE_API SIZE_T GetAllocatedSize() const;

	UE_API void PostSerialize(const FArchive& Ar);

protected:
	bool EnsureValidNum() const;
	void Empty();

	/** Points and stroke scales of the lassos */
	UPROPERTY()
	FDoodleStrokes Strokes;

	/** Fill opacities of the lassos. 0 or negative opacity disables fill. */
	UPROPERTY()
	TArray<float> FillOpacities;

	/** Brush styles (size, color, etc.) of the lassos */
	UPROPERTY()
	FDoodleBrushStyles BrushStyles;

	/** Core data of the primitives */
	UPROPERTY()
	FDoodlePrimitiveDescs Descs;

	/** Scene transform data of the primitives */
	UPROPERTY()
	FDoodleSceneTransforms SceneTransforms;

	/** Point ranges of the lassos, moved into 'Strokes' by PostSerialize */
	UPROPERTY()
	TArray<int32> PointRanges_DEPRECATED;

	/** Points of the lassos, moved into 'Strokes' by PostSerialize */
	UPROPERTY()
	TArray<FVector2f> Points_DEPRECATED;

	friend TStrokesProvider<FDoodleLassos>;
	friend TBrushStylesProvider<FDoodleLassos>;
	friend TPrimitiveDescsProvider<FDoodleLassos>;
	friend TSceneTransformsProvider<FDoodleLassos>;
};

} // UE::Doodle

template<>
struct TStructOpsTypeTraits<UE::Doodle::FDoodleLassos> : public TStructOpsTypeTraitsBase2<UE::Doodle::FDoodleLassos>
{
	enum
	{
		WithPostSerialize = true,
	};
};

#undef UE_API
