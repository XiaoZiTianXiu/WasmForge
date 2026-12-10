// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleFreeLine.h"
#include "Algo/IsSorted.h"
#include "Serialization/Archive.h"

namespace UE::Doodle
{

int32 FDoodleFreeLines::AddFreeLine(FFreeLine InFreeLine)
{
	return AddFreeLines({ MoveTemp(InFreeLine) });
}

int32 FDoodleFreeLines::AddFreeLines(const TArray<FFreeLine>& InFreeLines)
{
	return AddFreeLines(TArray<FFreeLine>(InFreeLines));
}

int32 FDoodleFreeLines::AddFreeLines(TArray<FFreeLine>&& InFreeLines)
{
	if (InFreeLines.IsEmpty())
	{
		return INDEX_NONE;
	}

	EnsureValidNum();
	EnsureValidStrokeScales();

	const int32 CurrentNum = Num();
	const int32 ReserveNum = CurrentNum + InFreeLines.Num();

	int32 PointNum = GetAllPoints().Num();
	int32 StrokeScaleNum = GetAllStrokeScales().Num();
	for (const FFreeLine& FreeLine : InFreeLines)
	{
		PointNum += FreeLine.Stroke.Points.Num();
		StrokeScaleNum += FreeLine.Stroke.Scales.Num();
	}

	ReserveStrokes(ReserveNum, PointNum, StrokeScaleNum);
	ReserveStyles(ReserveNum);
	ReserveDescs(ReserveNum);
	ReserveSceneTransforms(ReserveNum);

	for (FFreeLine& FreeLine : InFreeLines)
	{
		AddStroke(MoveTemp(FreeLine.Stroke));
		AddStyle(FreeLine.BrushStyle);
		AddDesc(FreeLine.Desc);
		AddSceneTransform(FreeLine.SceneTransform);
	}

	return CurrentNum;
}

void FDoodleFreeLines::Append(FDoodleFreeLines&& InOther)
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
	AppendStyles(MoveTemp(InOther.BrushStyles));
	AppendDescs(MoveTemp(InOther.Descs));
	AppendSceneTransforms(MoveTemp(InOther.SceneTransforms));

	InOther.Empty();
}

void FDoodleFreeLines::Remove(TConstArrayView<int32> InIndices)
{
	EnsureValidNum();
	EnsureValidStrokeScales();
	checkSlow(Algo::IsSorted(InIndices));

	RemoveStrokes(InIndices);
	RemoveStyles(InIndices);
	RemoveDescs(InIndices);
	RemoveSceneTransforms(InIndices);

	ShrinkStrokes();
	ShrinkStyles();
	ShrinkDescs();
	ShrinkSceneTransforms();
}

SIZE_T FDoodleFreeLines::GetAllocatedSize() const
{
	return GetStrokesAllocatedSize()
		+ GetStylesAllocatedSize()
		+ GetDescsAllocatedSize()
		+ GetSceneTransformsAllocatedSize();
}

void FDoodleFreeLines::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading())
	{
		return;
	}

	// Free lines saved before strokes are at the brush size
	if (!PointRanges_DEPRECATED.IsEmpty())
	{
		ResetStrokes(MoveTemp(PointRanges_DEPRECATED), MoveTemp(Points_DEPRECATED));
	}

	EnsureValidStrokeScales();
	EnsureValidNum();
}

bool FDoodleFreeLines::EnsureValidNum() const
{
	return ensureMsgf(Num() == BrushStyles.Num()
		&& Num() == Descs.Num()
		&& Num() == SceneTransforms.Num(), TEXT("Unexpected array number mismatch!"));
}

void FDoodleFreeLines::Empty()
{
	EmptyStrokes();
	EmptyStyles();
	EmptyDescs();
	EmptySceneTransforms();
}

} // UE::Doodle
