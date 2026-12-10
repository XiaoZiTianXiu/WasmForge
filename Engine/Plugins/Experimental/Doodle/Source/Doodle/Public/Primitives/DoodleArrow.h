// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "DoodleBrushStyle.h"
#include "DoodlePrimitive.h"
#include "DoodleSceneTransform.h"
#include "Math/Vector2D.h"
#include "UObject/StructOpsTypeTraits.h"
#include "DoodleArrow.generated.h"

#define UE_API DOODLE_API

class FArchive;

namespace UE::Doodle
{

UENUM()
enum class EDoodleArrowProperties : uint8
{
	None = 0,
	Bidirectional = 1 << 0,
};
ENUM_CLASS_FLAGS(EDoodleArrowProperties);

/** Mirrors the composition of an arrow in FDoodleArrows. Only used when adding. */
struct FArrow
{
	/** Start point of the arrow */
	FVector2f Start = FVector2f::ZeroVector;

	/** End point of the arrow */
	FVector2f End = FVector2f::ZeroVector;

	/** Arrow properties (e.g. if bidirectional) */
	EDoodleArrowProperties Properties = EDoodleArrowProperties::None;

	/** Brush style (size, color, etc.) of the arrow */
	FBrushStyle BrushStyle;

	/** Common data of the primitive */
	FPrimitiveDesc Desc;

	/** Scene transform of the primitive, applied to its geometry rather than baked into it */
	FPrimitiveSceneTransform SceneTransform;
};

/**
 * Struct of arrays of arrow data.
 * Each array (including the arrays in FDoodleBrushStyles, FDoodlePrimitiveDescs and FDoodleSceneTransforms) except 'Points' have the same number of elements,
 * where an arrow is composed by an entry at a given index of each array.
 * 'Points' will contain all the points of all arrows (group of 2 points).
 */
USTRUCT()
struct FDoodleArrows
#if CPP
	: public TBrushStylesProvider<FDoodleArrows>
	, public TPrimitiveDescsProvider<FDoodleArrows>
	, public TSceneTransformsProvider<FDoodleArrows>
#endif
{
	GENERATED_BODY()

	/** Adds an arrow with the given parameters. Returns the index to the added primitive */
	UE_API int32 AddArrow(FArrow InArrow);

	/** Adds arrows with the given parameters. Returns the index to the first added primitive, or INDEX_NONE if called with an empty array. */
	UE_API int32 AddArrows(TConstArrayView<FArrow> InArrows);

	UE_API void Append(FDoodleArrows&& InOther);
	UE_API void Remove(TConstArrayView<int32> InIndices);

	/** Returns the number of bytes allocated by the arrays of the arrows */
	UE_API SIZE_T GetAllocatedSize() const;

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

	/** Returns a view over the 2 points that compose the arrow at the given index, or an empty view (with ensure) if out of range */
	UE_API TConstArrayView<FVector2f> GetPoints(int32 InIndex) const;
	UE_API TArrayView<FVector2f> GetPointsMutable(int32 InIndex);

	TConstArrayView<EDoodleArrowProperties> GetProperties() const
	{
		return Properties;
	}
	TArrayView<EDoodleArrowProperties> GetPropertiesMutable()
	{
		return Properties;
	}

private:
	bool EnsureValidNum() const;
	void Empty();

	/** Points in local view box space. For an Arrow N, the points that compose it are Points[2*N] (start) and Points[2*N+1] (end) */
	UPROPERTY()
	TArray<FVector2f> Points;

	/** Properties of the arrows */
	UPROPERTY()
	TArray<EDoodleArrowProperties> Properties;

	/** Brush styles (size, color, etc.) of the arrows */
	UPROPERTY()
	FDoodleBrushStyles BrushStyles;

	/** Core data of the primitives */
	UPROPERTY()
	FDoodlePrimitiveDescs Descs;

	/** Scene transform data of the primitives */
	UPROPERTY()
	FDoodleSceneTransforms SceneTransforms;

	/** Start points of the arrows, folded into 'Points' by PostSerialize */
	UPROPERTY()
	TArray<FVector2f> Starts_DEPRECATED;

	/** End points of the arrows, folded into 'Points' by PostSerialize */
	UPROPERTY()
	TArray<FVector2f> Ends_DEPRECATED;

	friend TBrushStylesProvider<FDoodleArrows>;
	friend TPrimitiveDescsProvider<FDoodleArrows>;
	friend TSceneTransformsProvider<FDoodleArrows>;
};

} // UE::Doodle

template<>
struct TStructOpsTypeTraits<UE::Doodle::FDoodleArrows> : public TStructOpsTypeTraitsBase2<UE::Doodle::FDoodleArrows>
{
	enum
	{
		WithPostSerialize = true,
	};
};

#undef UE_API
