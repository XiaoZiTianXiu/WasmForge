// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleLine.h"
#include "Algo/IsSorted.h"
#include "DoodleUtils.h"
#include "Math/UnrealMathUtility.h"
#include "Serialization/Archive.h"

namespace UE::Doodle
{

TConstArrayView<FVector2f> FDoodleLines::GetPoints(int32 InIndex) const
{
	return GetGroupedViewSafe(TConstArrayView<FVector2f>(Points), 2, InIndex);
}

TArrayView<FVector2f> FDoodleLines::GetPointsMutable(int32 InIndex)
{
	return GetGroupedViewSafe(TArrayView<FVector2f>(Points), 2, InIndex);
}

int32 FDoodleLines::AddLine(FLine InLine)
{
	return AddLines(MakeArrayView(&InLine, 1));
}

int32 FDoodleLines::AddLines(TConstArrayView<FLine> InLines)
{
	if (InLines.IsEmpty())
	{
		return INDEX_NONE;
	}

	EnsureValidNum();

	const int32 CurrentNum = Num();
	const int32 ReserveNum = CurrentNum + InLines.Num();

	Points.Reserve(Points.Num() + InLines.Num() * 2);
	ReserveStyles(ReserveNum);
	ReserveDescs(ReserveNum);
	ReserveSceneTransforms(ReserveNum);

	for (const FLine& Line : InLines)
	{
		Points.Add(Line.Start);
		Points.Add(Line.End);

		AddStyle(Line.BrushStyle);
		AddDesc(Line.Desc);
		AddSceneTransform(Line.SceneTransform);
	}

	return CurrentNum;
}

void FDoodleLines::Append(FDoodleLines&& InOther)
{
	if (this == &InOther)
	{
		return;
	}

	EnsureValidNum();
	InOther.EnsureValidNum();

	Points.Append(MoveTemp(InOther.Points));
	AppendStyles(MoveTemp(InOther.BrushStyles));
	AppendDescs(MoveTemp(InOther.Descs));
	AppendSceneTransforms(MoveTemp(InOther.SceneTransforms));

	InOther.Empty();
}

void FDoodleLines::Remove(TConstArrayView<int32> InIndices)
{
	EnsureValidNum();
	checkSlow(Algo::IsSorted(InIndices));

	RemoveGroupsSafe(Points, 2, InIndices);
	RemoveStyles(InIndices);
	RemoveDescs(InIndices);
	RemoveSceneTransforms(InIndices);

	Points.Shrink();
	ShrinkStyles();
	ShrinkDescs();
	ShrinkSceneTransforms();
}

SIZE_T FDoodleLines::GetAllocatedSize() const
{
	return Points.GetAllocatedSize()
		+ GetStylesAllocatedSize()
		+ GetDescsAllocatedSize()
		+ GetSceneTransformsAllocatedSize();
}

void FDoodleLines::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading())
	{
		return;
	}

	if (Starts_DEPRECATED.IsEmpty() && Ends_DEPRECATED.IsEmpty())
	{
		return;
	}

	const int32 LineNum = FMath::Min(Starts_DEPRECATED.Num(), Ends_DEPRECATED.Num());

	Points.Reset(LineNum * 2);
	for (int32 Index = 0; Index < LineNum; ++Index)
	{
		Points.Add(Starts_DEPRECATED[Index]);
		Points.Add(Ends_DEPRECATED[Index]);
	}

	Starts_DEPRECATED.Empty();
	Ends_DEPRECATED.Empty();

	EnsureValidNum();
}

bool FDoodleLines::EnsureValidNum() const
{
	return ensureMsgf(Points.Num() == Descs.Num() * 2
		&& Descs.Num() == BrushStyles.Num()
		&& Descs.Num() == SceneTransforms.Num(), TEXT("Unexpected array number mismatch!"));
}

void FDoodleLines::Empty()
{
	Points.Empty();
	EmptyStyles();
	EmptyDescs();
	EmptySceneTransforms();
}

} // UE::Doodle
