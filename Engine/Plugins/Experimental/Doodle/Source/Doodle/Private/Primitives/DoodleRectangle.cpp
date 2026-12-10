// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleRectangle.h"
#include "Algo/IsSorted.h"
#include "DoodleUtils.h"

namespace UE::Doodle
{

int32 FDoodleRectangles::AddRectangle(FRectangle InRectangle)
{
	return AddRectangles(MakeArrayView(&InRectangle, 1));
}

int32 FDoodleRectangles::AddRectangles(TConstArrayView<FRectangle> InRectangles)
{
	if (InRectangles.IsEmpty())
	{
		return INDEX_NONE;
	}

	EnsureValidNum();

	const int32 CurrentNum = Num();
	const int32 ReserveNum = CurrentNum + InRectangles.Num();

	ReserveDescs(ReserveNum);
	Points.Reserve(ReserveNum);
	Sizes.Reserve(ReserveNum);
	FillOpacities.Reserve(ReserveNum);
	ReserveStyles(ReserveNum);
	ReserveSceneTransforms(ReserveNum);

	for (const FRectangle& Rectangle : InRectangles)
	{
		AddDesc(Rectangle.Desc);
		Points.Add(Rectangle.Point);
		Sizes.Add(Rectangle.Size);
		FillOpacities.Add(Rectangle.FillOpacity);
		AddStyle(Rectangle.BrushStyle);
		AddSceneTransform(Rectangle.SceneTransform);
	}

	return CurrentNum;
}

void FDoodleRectangles::Append(FDoodleRectangles&& InOther)
{
	if (this == &InOther)
	{
		return;
	}

	EnsureValidNum();
	InOther.EnsureValidNum();

	Points.Append(MoveTemp(InOther.Points));
	Sizes.Append(MoveTemp(InOther.Sizes));
	FillOpacities.Append(MoveTemp(InOther.FillOpacities));
	AppendStyles(MoveTemp(InOther.BrushStyles));
	AppendDescs(MoveTemp(InOther.Descs));
	AppendSceneTransforms(MoveTemp(InOther.SceneTransforms));

	InOther.Empty();
}

void FDoodleRectangles::Remove(TConstArrayView<int32> InIndices)
{
	EnsureValidNum();
	checkSlow(Algo::IsSorted(InIndices));

	RemoveGroupsSafe(Points, 1, InIndices);
	RemoveGroupsSafe(Sizes, 1, InIndices);
	RemoveGroupsSafe(FillOpacities, 1, InIndices);
	RemoveStyles(InIndices);
	RemoveDescs(InIndices);
	RemoveSceneTransforms(InIndices);

	Points.Shrink();
	Sizes.Shrink();
	FillOpacities.Shrink();
	ShrinkStyles();
	ShrinkDescs();
	ShrinkSceneTransforms();
}

SIZE_T FDoodleRectangles::GetAllocatedSize() const
{
	return Points.GetAllocatedSize()
		+ Sizes.GetAllocatedSize()
		+ FillOpacities.GetAllocatedSize()
		+ GetStylesAllocatedSize()
		+ GetDescsAllocatedSize()
		+ GetSceneTransformsAllocatedSize();
}

bool FDoodleRectangles::EnsureValidNum() const
{
	return ensureMsgf(Points.Num() == Sizes.Num()
		&& Points.Num() == FillOpacities.Num()
		&& Points.Num() == BrushStyles.Num()
		&& Points.Num() == Descs.Num()
		&& Points.Num() == SceneTransforms.Num(), TEXT("Unexpected array number mismatch!"));
}

void FDoodleRectangles::Empty()
{
	Points.Empty();
	Sizes.Empty();
	FillOpacities.Empty();
	EmptyStyles();
	EmptyDescs();
	EmptySceneTransforms();
}

} // UE::Doodle
