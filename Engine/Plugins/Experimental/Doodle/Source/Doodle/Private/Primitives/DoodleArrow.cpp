// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleArrow.h"
#include "Algo/IsSorted.h"
#include "DoodleUtils.h"
#include "Math/UnrealMathUtility.h"
#include "Serialization/Archive.h"

namespace UE::Doodle
{

TConstArrayView<FVector2f> FDoodleArrows::GetPoints(int32 InIndex) const
{
	return GetGroupedViewSafe(TConstArrayView<FVector2f>(Points), 2, InIndex);
}

TArrayView<FVector2f> FDoodleArrows::GetPointsMutable(int32 InIndex)
{
	return GetGroupedViewSafe(TArrayView<FVector2f>(Points), 2, InIndex);
}

int32 FDoodleArrows::AddArrow(FArrow InArrow)
{
	return AddArrows(MakeArrayView(&InArrow, 1));
}

int32 FDoodleArrows::AddArrows(TConstArrayView<FArrow> InArrows)
{
	if (InArrows.IsEmpty())
	{
		return INDEX_NONE;
	}

	EnsureValidNum();

	const int32 CurrentNum = Num();
	const int32 ReserveNum = CurrentNum + InArrows.Num();

	Points.Reserve(Points.Num() + InArrows.Num() * 2);
	Properties.Reserve(ReserveNum);
	ReserveStyles(ReserveNum);
	ReserveDescs(ReserveNum);
	ReserveSceneTransforms(ReserveNum);

	for (const FArrow& Arrow : InArrows)
	{
		Points.Add(Arrow.Start);
		Points.Add(Arrow.End);

		Properties.Add(Arrow.Properties);
		AddStyle(Arrow.BrushStyle);
		AddDesc(Arrow.Desc);
		AddSceneTransform(Arrow.SceneTransform);
	}

	return CurrentNum;
}

void FDoodleArrows::Append(FDoodleArrows&& InOther)
{
	if (this == &InOther)
	{
		return;
	}

	EnsureValidNum();
	InOther.EnsureValidNum();

	Points.Append(MoveTemp(InOther.Points));
	Properties.Append(MoveTemp(InOther.Properties));
	AppendStyles(MoveTemp(InOther.BrushStyles));
	AppendDescs(MoveTemp(InOther.Descs));
	AppendSceneTransforms(MoveTemp(InOther.SceneTransforms));

	InOther.Empty();
}

void FDoodleArrows::Remove(TConstArrayView<int32> InIndices)
{
	EnsureValidNum();
	checkSlow(Algo::IsSorted(InIndices));

	RemoveGroupsSafe(Points, 2, InIndices);
	RemoveGroupsSafe(Properties, 1, InIndices);
	RemoveStyles(InIndices);
	RemoveDescs(InIndices);
	RemoveSceneTransforms(InIndices);

	Points.Shrink();
	Properties.Shrink();

	ShrinkStyles();
	ShrinkDescs();
	ShrinkSceneTransforms();
}

SIZE_T FDoodleArrows::GetAllocatedSize() const
{
	return Points.GetAllocatedSize()
		+ Properties.GetAllocatedSize()
		+ GetStylesAllocatedSize()
		+ GetDescsAllocatedSize()
		+ GetSceneTransformsAllocatedSize();
}

void FDoodleArrows::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading())
	{
		return;
	}

	if (Starts_DEPRECATED.IsEmpty() && Ends_DEPRECATED.IsEmpty())
	{
		return;
	}

	const int32 ArrowNum = FMath::Min(Starts_DEPRECATED.Num(), Ends_DEPRECATED.Num());

	Points.Reset(ArrowNum * 2);
	for (int32 Index = 0; Index < ArrowNum; ++Index)
	{
		Points.Add(Starts_DEPRECATED[Index]);
		Points.Add(Ends_DEPRECATED[Index]);
	}

	Starts_DEPRECATED.Empty();
	Ends_DEPRECATED.Empty();

	EnsureValidNum();
}

bool FDoodleArrows::EnsureValidNum() const
{
	return ensureMsgf(Points.Num() == Descs.Num() * 2
		&& Descs.Num() == Properties.Num()
		&& Descs.Num() == BrushStyles.Num()
		&& Descs.Num() == SceneTransforms.Num(), TEXT("Unexpected array number mismatch!"));
}

void FDoodleArrows::Empty()
{
	Points.Empty();
	Properties.Empty();
	EmptyStyles();
	EmptyDescs();
	EmptySceneTransforms();
}

} // UE::Doodle
