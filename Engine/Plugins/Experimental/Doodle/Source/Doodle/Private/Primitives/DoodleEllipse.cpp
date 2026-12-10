// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleEllipse.h"
#include "Algo/IsSorted.h"
#include "DoodleUtils.h"

namespace UE::Doodle
{

int32 FDoodleEllipses::AddEllipse(FEllipse InEllipse)
{
	return AddEllipses(MakeArrayView(&InEllipse, 1));
}

int32 FDoodleEllipses::AddEllipses(TConstArrayView<FEllipse> InEllipses)
{
	if (InEllipses.IsEmpty())
	{
		return INDEX_NONE;
	}

	EnsureValidNum();

	const int32 CurrentNum = Num();
	const int32 ReserveNum = CurrentNum + InEllipses.Num();

	Centers.Reserve(ReserveNum);
	Radii.Reserve(ReserveNum);
	FillOpacities.Reserve(ReserveNum);
	ReserveStyles(ReserveNum);
	ReserveDescs(ReserveNum);
	ReserveSceneTransforms(ReserveNum);

	for (const FEllipse& Ellipse : InEllipses)
	{
		Centers.Add(Ellipse.Center);
		Radii.Add(Ellipse.Radius);
		FillOpacities.Add(Ellipse.FillOpacity);
		AddStyle(Ellipse.BrushStyle);
		AddDesc(Ellipse.Desc);
		AddSceneTransform(Ellipse.SceneTransform);
	}

	return CurrentNum;
}

void FDoodleEllipses::Append(FDoodleEllipses&& InOther)
{
	if (this == &InOther)
	{
		return;
	}

	EnsureValidNum();
	InOther.EnsureValidNum();

	Centers.Append(MoveTemp(InOther.Centers));
	Radii.Append(MoveTemp(InOther.Radii));
	FillOpacities.Append(MoveTemp(InOther.FillOpacities));
	AppendStyles(MoveTemp(InOther.BrushStyles));
	AppendDescs(MoveTemp(InOther.Descs));
	AppendSceneTransforms(MoveTemp(InOther.SceneTransforms));

	InOther.Empty();
}

void FDoodleEllipses::Remove(TConstArrayView<int32> InIndices)
{
	EnsureValidNum();
	checkSlow(Algo::IsSorted(InIndices));

	RemoveGroupsSafe(Centers, 1, InIndices);
	RemoveGroupsSafe(Radii, 1, InIndices);
	RemoveGroupsSafe(FillOpacities, 1, InIndices);
	RemoveStyles(InIndices);
	RemoveDescs(InIndices);
	RemoveSceneTransforms(InIndices);

	Centers.Shrink();
	Radii.Shrink();
	FillOpacities.Shrink();
	ShrinkStyles();
	ShrinkDescs();
	ShrinkSceneTransforms();
}

SIZE_T FDoodleEllipses::GetAllocatedSize() const
{
	return Centers.GetAllocatedSize()
		+ Radii.GetAllocatedSize()
		+ FillOpacities.GetAllocatedSize()
		+ GetStylesAllocatedSize()
		+ GetDescsAllocatedSize()
		+ GetSceneTransformsAllocatedSize();
}

bool FDoodleEllipses::EnsureValidNum() const
{
	return ensureMsgf(Centers.Num() == Radii.Num()
		&& Centers.Num() == FillOpacities.Num()
		&& Centers.Num() == BrushStyles.Num()
		&& Centers.Num() == Descs.Num()
		&& Centers.Num() == SceneTransforms.Num(), TEXT("Unexpected array number mismatch!"));
}

void FDoodleEllipses::Empty()
{
	Centers.Empty();
	Radii.Empty();
	FillOpacities.Empty();
	EmptyStyles();
	EmptyDescs();
	EmptySceneTransforms();
}

} // UE::Doodle
