// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleTriangle.h"
#include "Algo/IsSorted.h"
#include "DoodleUtils.h"

namespace UE::Doodle
{

TConstArrayView<FVector2f> FDoodleTriangles::GetPoints(int32 InIndex) const
{
	return GetGroupedViewSafe(TConstArrayView<FVector2f>(Points), 3, InIndex);
}

TArrayView<FVector2f> FDoodleTriangles::GetPointsMutable(int32 InIndex)
{
	return GetGroupedViewSafe(TArrayView<FVector2f>(Points), 3, InIndex);
}

int32 FDoodleTriangles::AddTriangle(FTriangle InTriangle)
{
	return AddTriangles(MakeArrayView(&InTriangle, 1));
}

int32 FDoodleTriangles::AddTriangles(TConstArrayView<FTriangle> InTriangles)
{
	if (InTriangles.IsEmpty())
	{
		return INDEX_NONE;
	}

	EnsureValidNum();

	const int32 CurrentNum = Num();
	const int32 ReserveNum = CurrentNum + InTriangles.Num();

	Points.Reserve(Points.Num() + InTriangles.Num() * 3);
	FillOpacities.Reserve(ReserveNum);
	ReserveStyles(ReserveNum);
	ReserveDescs(ReserveNum);
	ReserveSceneTransforms(ReserveNum);

	for (const FTriangle& Triangle : InTriangles)
	{
		Points.Add(Triangle.Points[0]);
		Points.Add(Triangle.Points[1]);
		Points.Add(Triangle.Points[2]);

		FillOpacities.Add(Triangle.FillOpacity);
		AddStyle(Triangle.BrushStyle);
		AddDesc(Triangle.Desc);
		AddSceneTransform(Triangle.SceneTransform);
	}

	return CurrentNum;
}

void FDoodleTriangles::Append(FDoodleTriangles&& InOther)
{
	if (this == &InOther)
	{
		return;
	}

	EnsureValidNum();
	InOther.EnsureValidNum();

	Points.Append(MoveTemp(InOther.Points));
	FillOpacities.Append(MoveTemp(InOther.FillOpacities));
	AppendStyles(MoveTemp(InOther.BrushStyles));
	AppendDescs(MoveTemp(InOther.Descs));
	AppendSceneTransforms(MoveTemp(InOther.SceneTransforms));

	InOther.Empty();
}

void FDoodleTriangles::Remove(TConstArrayView<int32> InIndices)
{
	EnsureValidNum();
	checkSlow(Algo::IsSorted(InIndices));

	RemoveGroupsSafe(Points, 3, InIndices);
	RemoveGroupsSafe(FillOpacities, 1, InIndices);
	RemoveStyles(InIndices);
	RemoveDescs(InIndices);
	RemoveSceneTransforms(InIndices);

	Points.Shrink();
	FillOpacities.Shrink();
	ShrinkStyles();
	ShrinkDescs();
	ShrinkSceneTransforms();
}

SIZE_T FDoodleTriangles::GetAllocatedSize() const
{
	return Points.GetAllocatedSize()
		+ FillOpacities.GetAllocatedSize()
		+ GetStylesAllocatedSize()
		+ GetDescsAllocatedSize()
		+ GetSceneTransformsAllocatedSize();
}

bool FDoodleTriangles::EnsureValidNum() const
{
	return ensureMsgf(Points.Num() == Descs.Num() * 3
		&& Descs.Num() == FillOpacities.Num()
		&& Descs.Num() == BrushStyles.Num()
		&& Descs.Num() == SceneTransforms.Num(), TEXT("Unexpected array number mismatch!"));
}

void FDoodleTriangles::Empty()
{
	Points.Empty();
	FillOpacities.Empty();
	EmptyStyles();
	EmptyDescs();
	EmptySceneTransforms();
}

} // UE::Doodle
