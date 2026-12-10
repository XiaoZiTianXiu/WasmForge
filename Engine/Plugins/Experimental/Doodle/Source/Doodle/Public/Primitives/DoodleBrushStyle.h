// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Math/Color.h"
#include "DoodleBrushStyle.generated.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

/** Mirrors the composition of a brush style in FDoodleBrushStyles. Only used when adding brush styles */
struct FBrushStyle
{
	/** Size of the brush in view box space */
	float Size = 1.f;

	/** Color of the brush */
	FLinearColor Color = FLinearColor::White;
};

/** Contains all the brush styles for drawing a primitive */
USTRUCT()
struct FDoodleBrushStyles
{
	GENERATED_BODY()

	int32 Num() const
	{
		return BrushSizes.Num();
	}

	TConstArrayView<float> GetBrushSizes() const
	{
		return BrushSizes;
	}
	TArrayView<float> GetBrushSizesMutable()
	{
		return BrushSizes;
	}

	TConstArrayView<FLinearColor> GetBrushColors() const
	{
		return BrushColors;
	}
	TArrayView<FLinearColor> GetBrushColorsMutable()
	{
		return BrushColors;
	}

private:
	/** Adds a brush style to the arrays. Internal only when adding primitives. */
	UE_API void AddStyle(const FBrushStyle& InStyle);

	/** Reserve a new number of brushes. Behaves in the same way reserving containers do */
	UE_API void ReserveStyles(int32 InNum);

	/** Appends existing styles to this one */
	UE_API void AppendStyles(FDoodleBrushStyles&& InOther);

	/** Removes the styles at the given indices, preserving the order of the remaining elements. The indices must be sorted. Invalid indices are skipped. */
	UE_API void RemoveStyles(TConstArrayView<int32> InSortedIndices);

	/** Shrinks the arrays in this structure */
	UE_API void ShrinkStyles();

	/** Empties the arrays in styles */
	UE_API void EmptyStyles();

	/** Returns the number of bytes allocated by the arrays in styles */
	UE_API SIZE_T GetStylesAllocatedSize() const;

	/** Describes the brush sizes in view box space */
	UPROPERTY()
	TArray<float> BrushSizes;

	/** Describes the brush colors used for the primitives  */
	UPROPERTY()
	TArray<FLinearColor> BrushColors;

	template<typename InPrimitive>
	friend struct TBrushStylesProvider;
};

/** Provides array view getters for all the properties of a brush style, and protected functions for safely manipulating the arrays in the FDoodleBrushStyles struct  */
template<typename InPrimitive>
struct TBrushStylesProvider
{
	const FDoodleBrushStyles& GetBrushStyles() const
	{
		return static_cast<const InPrimitive*>(this)->BrushStyles;
	}
	FDoodleBrushStyles& GetBrushStylesMutable()
	{
		return static_cast<InPrimitive*>(this)->BrushStyles;
	}

	TConstArrayView<float> GetBrushSizes() const
	{
		return GetBrushStyles().BrushSizes;
	}
	TArrayView<float> GetBrushSizesMutable()
	{
		return GetBrushStylesMutable().BrushSizes;
	}

	TConstArrayView<FLinearColor> GetBrushColors() const
	{
		return GetBrushStyles().BrushColors;
	}
	TArrayView<FLinearColor> GetBrushColorsMutable()
	{
		return GetBrushStylesMutable().BrushColors;
	}

protected:
	void AddStyle(const FBrushStyle& InStyle)
	{
		GetBrushStylesMutable().AddStyle(InStyle);
	}

	void ReserveStyles(int32 InNum)
	{
		GetBrushStylesMutable().ReserveStyles(InNum);
	}

	void AppendStyles(FDoodleBrushStyles&& InOther)
	{
		GetBrushStylesMutable().AppendStyles(MoveTemp(InOther));
	}

	void RemoveStyles(TConstArrayView<int32> InSortedIndices)
	{
		GetBrushStylesMutable().RemoveStyles(InSortedIndices);
	}

	void ShrinkStyles()
	{
		GetBrushStylesMutable().ShrinkStyles();
	}

	void EmptyStyles()
	{
		GetBrushStylesMutable().EmptyStyles();
	}

	SIZE_T GetStylesAllocatedSize() const
	{
		return GetBrushStyles().GetStylesAllocatedSize();
	}
};

} // UE::Doodle

#undef UE_API
