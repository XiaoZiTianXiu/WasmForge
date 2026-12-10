// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleLasso.h"
#include "Algo/IsSorted.h"
#include "DoodleUtils.h"
#include "Serialization/Archive.h"

namespace UE::Doodle
{

int32 FDoodleLassos::AddLasso(FLasso InLasso)
{
	return AddLassos({ MoveTemp(InLasso) });
}

int32 FDoodleLassos::AddLassos(const TArray<FLasso>& InLassos)
{
	return AddLassos(TArray<FLasso>(InLassos));
}

int32 FDoodleLassos::AddLassos(TArray<FLasso>&& InLassos)
{
	if (InLassos.IsEmpty())
	{
		return INDEX_NONE;
	}

	EnsureValidNum();
	EnsureValidStrokeScales();

	const int32 CurrentNum = Num();
	const int32 ReserveNum = CurrentNum + InLassos.Num();

	int32 PointNum = GetAllPoints().Num();
	int32 StrokeScaleNum = GetAllStrokeScales().Num();
	for (const FLasso& Lasso : InLassos)
	{
		PointNum += Lasso.Stroke.Points.Num();
		StrokeScaleNum += Lasso.Stroke.Scales.Num();
	}

	ReserveStrokes(ReserveNum, PointNum, StrokeScaleNum);
	FillOpacities.Reserve(ReserveNum);
	ReserveStyles(ReserveNum);
	ReserveDescs(ReserveNum);
	ReserveSceneTransforms(ReserveNum);

	for (FLasso& Lasso : InLassos)
	{
		AddStroke(MoveTemp(Lasso.Stroke));
		FillOpacities.Add(Lasso.FillOpacity);
		AddStyle(Lasso.BrushStyle);
		AddDesc(Lasso.Desc);
		AddSceneTransform(Lasso.SceneTransform);
	}

	return CurrentNum;
}

void FDoodleLassos::Append(FDoodleLassos&& InOther)
{
	if (this == &InOther)
	{
		return;
	}

	EnsureValidNum();
	InOther.EnsureValidNum();

	EnsureValidStrokeScales();
	InOther.EnsureValidStrokeScales();

	AppendStrokes(MoveTemp(InOther.Strokes));
	FillOpacities.Append(MoveTemp(InOther.FillOpacities));
	AppendStyles(MoveTemp(InOther.BrushStyles));
	AppendDescs(MoveTemp(InOther.Descs));
	AppendSceneTransforms(MoveTemp(InOther.SceneTransforms));

	InOther.Empty();
}

void FDoodleLassos::Remove(TConstArrayView<int32> InIndices)
{
	EnsureValidNum();
	EnsureValidStrokeScales();
	checkSlow(Algo::IsSorted(InIndices));

	RemoveStrokes(InIndices);
	RemoveGroupsSafe(FillOpacities, 1, InIndices);
	RemoveStyles(InIndices);
	RemoveDescs(InIndices);
	RemoveSceneTransforms(InIndices);

	ShrinkStrokes();
	FillOpacities.Shrink();
	ShrinkStyles();
	ShrinkDescs();
	ShrinkSceneTransforms();
}

SIZE_T FDoodleLassos::GetAllocatedSize() const
{
	return GetStrokesAllocatedSize()
		+ FillOpacities.GetAllocatedSize()
		+ GetStylesAllocatedSize()
		+ GetDescsAllocatedSize()
		+ GetSceneTransformsAllocatedSize();
}

void FDoodleLassos::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading())
	{
		return;
	}

	// Lassos saved before strokes are at the brush size
	if (!PointRanges_DEPRECATED.IsEmpty())
	{
		ResetStrokes(MoveTemp(PointRanges_DEPRECATED), MoveTemp(Points_DEPRECATED));
	}

	EnsureValidStrokeScales();
	EnsureValidNum();
}

bool FDoodleLassos::EnsureValidNum() const
{
	return ensureMsgf(Num() == FillOpacities.Num()
		&& Num() == BrushStyles.Num()
		&& Num() == Descs.Num()
		&& Num() == SceneTransforms.Num(), TEXT("Unexpected array number mismatch!"));
}

void FDoodleLassos::Empty()
{
	EmptyStrokes();
	FillOpacities.Empty();
	EmptyStyles();
	EmptyDescs();
	EmptySceneTransforms();
}

} // UE::Doodle
