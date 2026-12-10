// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/ContainersFwd.h"
#include "DoodleStroke.h"
#include "Math/Vector2D.h"
#include "Misc/Guid.h"
#include "UObject/StructOpsTypeTraits.h"
#include "DoodleEraser.generated.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

/** A path to erase from one primitive. See ErasePrimitives. */
struct FErasePath
{
	/** Id of the primitive to erase from */
	FGuid PrimitiveId;

	/** Points along the path, in the view box space of the scene */
	TArray<FVector2f> Points;

	/** Multiple of the eraser's width at each point: one per point, or empty for the eraser's width throughout */
	TArray<float> Scales;
};

/** How much an eraser erases across its width */
struct FEraserTip
{
	/** How much one stroke erases at most, from 0 to 1 */
	float Opacity = 1.f;

	/** Fraction of the radius that erases at full opacity, from 0 to 1. Past it, the opacity fades to nothing at the edge. */
	float Hardness = 1.f;

	/** Returns whether the tip erases fully, with a hard edge */
	UE_API bool IsHard() const;

	/** Gets the fraction of the radius that the tip erases fully. It is negative when the tip erases nothing fully. */
	UE_API float GetFullEraseScale() const;
};

/** Style of an eraser */
struct FEraserStyle
{
	/** Width at full pressure, in the view box space of the scene */
	float Size = 0.f;

	/** How much the eraser erases across its width */
	FEraserTip Tip;
};

/**
 * Struct of arrays of erasers. Each entry hides the area along a path of an eraser from one primitive.
 * Each array (including the arrays in Strokes) except the points and stroke scales has one element per entry.
 */
USTRUCT()
struct FDoodleErasers
#if CPP
	: public TStrokesProvider<FDoodleErasers>
#endif
{
	GENERATED_BODY()

	int32 Num() const
	{
		return Ids.Num();
	}

	TConstArrayView<FGuid> GetIds() const
	{
		return Ids;
	}

	TConstArrayView<FGuid> GetPrimitiveIds() const
	{
		return PrimitiveIds;
	}

	TConstArrayView<float> GetBrushSizes() const
	{
		return BrushSizes;
	}
	TArrayView<float> GetBrushSizesMutable()
	{
		return BrushSizes;
	}

	TConstArrayView<float> GetOpacities() const
	{
		return Opacities;
	}

	TConstArrayView<float> GetHardnesses() const
	{
		return Hardnesses;
	}

	/** Style of the entry at the given index */
	UE_API FEraserStyle GetStyle(int32 InIndex) const;

	/** Adds an entry erasing the area along the given points from the given primitive, with the eraser of the given id and style */
	UE_API void AddEraser(const FGuid& InId, const FGuid& InPrimitiveId, TConstArrayView<FVector2f> InPoints, TConstArrayView<float> InScales, const FEraserStyle& InStyle);

	/** Removes the entries of the given primitives. Returns true if any was removed. */
	UE_API bool RemoveErasers(const TSet<FGuid>& InPrimitiveIds);

	UE_API void Append(FDoodleErasers&& InOther);

	/** Returns the number of bytes allocated by the arrays of the erasers */
	UE_API SIZE_T GetAllocatedSize() const;

	UE_API void PostSerialize(const FArchive& Ar);

protected:
	bool EnsureValidNum() const;
	void Empty();

	/** Id of the eraser of each entry */
	UPROPERTY()
	TArray<FGuid> Ids;

	/** Id of the primitive each entry erases */
	UPROPERTY()
	TArray<FGuid> PrimitiveIds;

	/** Points of the entries, relative to their primitive's offset, and their stroke scales */
	UPROPERTY()
	FDoodleStrokes Strokes;

	/** Widths of the erasers in view box space */
	UPROPERTY()
	TArray<float> BrushSizes;

	/** How much each entry's stroke erases at most */
	UPROPERTY()
	TArray<float> Opacities;

	/** Fraction of each entry's radius that erases at full opacity */
	UPROPERTY()
	TArray<float> Hardnesses;

	friend TStrokesProvider<FDoodleErasers>;
};

} // UE::Doodle

template<>
struct TStructOpsTypeTraits<UE::Doodle::FDoodleErasers> : public TStructOpsTypeTraitsBase2<UE::Doodle::FDoodleErasers>
{
	enum
	{
		WithPostSerialize = true,
	};
};

#undef UE_API
