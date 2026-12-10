// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "DoodleBrushStyle.h"
#include "DoodlePrimitive.h"
#include "DoodleSceneTransform.h"
#include "Math/Vector2D.h"
#include "DoodleEllipse.generated.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

/** Mirrors the composition of an ellipse in FDoodleEllipses. Only used when adding. */
struct FEllipse
{
	/** Center position of the ellipse in local space */
	FVector2f Center = FVector2f::ZeroVector;

	/** Radius of the ellipse in local space */
	FVector2f Radius = FVector2f::ZeroVector;

	/** Fill opacity of the ellipse. If zero or negative, no fill will be applied. */
	float FillOpacity = 0.f;

	/** Brush style (size, color, etc.) of the ellipse */
	FBrushStyle BrushStyle;

	/** Common data of the primitive */
	FPrimitiveDesc Desc;

	/** Scene transform of the primitive, applied to its geometry rather than baked into it */
	FPrimitiveSceneTransform SceneTransform;
};

/**
 * Struct of arrays of ellipse data.
 * Each array (including the arrays in BrushStyles, Descs and SceneTransforms) have the same number of elements,
 * where an ellipse is composed by an entry at a given index of each array.
 */
USTRUCT()
struct FDoodleEllipses
#if CPP
	: public TBrushStylesProvider<FDoodleEllipses>
	, public TPrimitiveDescsProvider<FDoodleEllipses>
	, public TSceneTransformsProvider<FDoodleEllipses>
#endif
{
	GENERATED_BODY()

	/** Adds an ellipse with the given parameters. Returns the index to the added primitive */
	UE_API int32 AddEllipse(FEllipse InEllipse);

	/** Adds ellipses with the given parameters. Returns the index to the first added primitive, or INDEX_NONE if called with an empty array. */
	UE_API int32 AddEllipses(TConstArrayView<FEllipse> InEllipses);

	UE_API void Append(FDoodleEllipses&& InOther);
	UE_API void Remove(TConstArrayView<int32> InIndices);

	/** Returns the number of bytes allocated by the arrays of the ellipses */
	UE_API SIZE_T GetAllocatedSize() const;

	int32 Num() const
	{
		return Centers.Num();
	}

	TConstArrayView<FVector2f> GetCenters() const
	{
		return Centers;
	}
	TArrayView<FVector2f> GetCentersMutable()
	{
		return Centers;
	}

	TConstArrayView<FVector2f> GetRadii() const
	{
		return Radii;
	}
	TArrayView<FVector2f> GetRadiiMutable()
	{
		return Radii;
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

	/** Positions of the ellipses' centers in local view box space */
	UPROPERTY()
	TArray<FVector2f> Centers;

	/** Radii of the ellipses in local view box space */
	UPROPERTY()
	TArray<FVector2f> Radii;

	/** Fill opacities of the ellipses. 0 or negative opacity disables fill. */
	UPROPERTY()
	TArray<float> FillOpacities;

	/** Brush styles (size, color, etc.) of the ellipses */
	UPROPERTY()
	FDoodleBrushStyles BrushStyles;

	/** Core data of the primitives */
	UPROPERTY()
	FDoodlePrimitiveDescs Descs;

	/** Scene transform data of the primitives */
	UPROPERTY()
	FDoodleSceneTransforms SceneTransforms;

	friend TBrushStylesProvider<FDoodleEllipses>;
	friend TPrimitiveDescsProvider<FDoodleEllipses>;
	friend TSceneTransformsProvider<FDoodleEllipses>;
};

} // UE::Doodle

#undef UE_API
