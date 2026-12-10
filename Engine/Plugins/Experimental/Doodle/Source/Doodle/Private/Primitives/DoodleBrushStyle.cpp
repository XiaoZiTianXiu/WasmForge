// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleBrushStyle.h"
#include "DoodleUtils.h"

namespace UE::Doodle
{

void FDoodleBrushStyles::AddStyle(const FBrushStyle& InStyle)
{
	BrushSizes.Add(InStyle.Size);
	BrushColors.Add(InStyle.Color);
}

void FDoodleBrushStyles::ReserveStyles(int32 InNum)
{
	BrushSizes.Reserve(InNum);
	BrushColors.Reserve(InNum);
}

void FDoodleBrushStyles::AppendStyles(FDoodleBrushStyles&& InOther)
{
	BrushSizes.Append(MoveTemp(InOther.BrushSizes));
	BrushColors.Append(MoveTemp(InOther.BrushColors));
}

void FDoodleBrushStyles::RemoveStyles(TConstArrayView<int32> InSortedIndices)
{
	RemoveGroupsSafe(BrushSizes, 1, InSortedIndices);
	RemoveGroupsSafe(BrushColors, 1, InSortedIndices);
}

void FDoodleBrushStyles::ShrinkStyles()
{
	BrushSizes.Shrink();
	BrushColors.Shrink();
}

void FDoodleBrushStyles::EmptyStyles()
{
	BrushSizes.Empty();
	BrushColors.Empty();
}

SIZE_T FDoodleBrushStyles::GetStylesAllocatedSize() const
{
	return BrushSizes.GetAllocatedSize() + BrushColors.GetAllocatedSize();
}

} // UE::Doodle
