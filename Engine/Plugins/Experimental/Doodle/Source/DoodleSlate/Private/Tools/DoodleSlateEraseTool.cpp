// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/DoodleSlateEraseTool.h"
#include "Async/ParallelFor.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "DoodleScene.h"
#include "DoodleSceneFunctions.h"
#include "DoodleView.h"
#include "Math/Box2D.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Primitives/DoodleEraser.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Tools/DoodleSlateToolContext.h"
#include "Tools/DoodleSlateToolFunctions.h"

#define LOCTEXT_NAMESPACE "DoodleSlateEraseTool"

namespace UE::Doodle
{

FSlateEraseTool::FSlateEraseTool(FSlateEraseToolOptions InOptions)
	: Options(MoveTemp(InOptions))
{
}

void FSlateEraseTool::OnStart(const FSlateToolContext& InContext)
{
	if (!Stroke.Start(InContext, FSlateStrokeStartParams{ .BrushSize = Options.Size, .SizeCurve = &Options.PressureSizeCurve }))
	{
		return;
	}

	EraserId = FGuid::NewGuid();

	UpdateEraseMask(InContext, /*InFirstChangedPointIndex*/0);
}

void FSlateEraseTool::OnUpdate(const FSlateToolContext& InContext)
{
	AddContextPoints(InContext);
}

void FSlateEraseTool::OnCommit(const FSlateToolContext& InContext)
{
	if (!EraserId.IsValid())
	{
		return;
	}

	// Late packets still belong to the drag
	AddContextPoints(InContext);
	Erase(InContext);

	// The scenes are erased now, so they no longer need hiding
	InContext.Canvas.ClearEraseMask();
	bMaskingPath = false;
}

void FSlateEraseTool::OnEnd(const FSlateToolContext& InContext)
{
	// A drag that ends without a commit erases nothing
	if (bMaskingPath)
	{
		InContext.Canvas.ClearEraseMask();
		bMaskingPath = false;
	}

	EraserId.Invalidate();
	Stroke.Reset();
}

int32 FSlateEraseTool::OnPaint(const FSlateToolPaintArgs& InArgs) const
{
	constexpr FLinearColor CursorColor(1.f, 1.f, 1.f, 0.6f);

	// Only an eraser being dragged shows its pressure width
	return PaintBrushCursor(InArgs, EraserId.IsValid() ? TipWidth : Options.Size, CursorColor);
}

EMouseCursor::Type FSlateEraseTool::OnCursorQuery() const
{
	return EMouseCursor::None;
}

void FSlateEraseTool::AddContextPoints(const FSlateToolContext& InContext)
{
	if (!EraserId.IsValid())
	{
		return;
	}

	const int32 FirstChangedPointIndex = Stroke.AddContextPoints(InContext);
	if (FirstChangedPointIndex != INDEX_NONE)
	{
		UpdateEraseMask(InContext, FirstChangedPointIndex);
	}
}

void FSlateEraseTool::UpdateEraseMask(const FSlateToolContext& InContext, int32 InFirstChangedPointIndex)
{
	const TConstArrayView<FVector2f> Points = Stroke.GetPoints();
	const TConstArrayView<float> Pressures = Stroke.GetPressures();
	if (Points.IsEmpty())
	{
		return;
	}

	const float BrushRadius = Stroke.GetBrushSize() * 0.5f;

	TArray<float> Radii;
	Radii.Reserve(Points.Num() - InFirstChangedPointIndex);
	for (const float Pressure : Pressures.RightChop(InFirstChangedPointIndex))
	{
		Radii.Add(BrushRadius * Stroke.GetStrokeScale(Pressure));
	}

	InContext.Canvas.UpdateEraseMaskPath(InFirstChangedPointIndex, Points.RightChop(InFirstChangedPointIndex), Radii, GetStyle());
	bMaskingPath = true;

	TipWidth = Stroke.GetBrushSize() * Stroke.GetStrokeScale(Pressures.Last());
}

FEraserStyle FSlateEraseTool::GetStyle() const
{
	return FEraserStyle{ .Size = Stroke.GetBrushSize(), .Tip = { .Opacity = Options.Opacity, .Hardness = Options.Hardness } };
}

TArray<TArray<FGuid>> FSlateEraseTool::HitTestSegments(const FSlateToolContext& InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UE::Doodle::HitTestEraseSegments);

	const TConstArrayView<FVector2f> Points = Stroke.GetPoints();
	const TConstArrayView<float> Pressures = Stroke.GetPressures();
	const float BrushRadius = Stroke.GetBrushSize() * 0.5f;
	const FViewTransform ViewTransform = InContext.Canvas.GetViewTransform();
	const ISlateToolContextCanvas& Canvas = InContext.Canvas;

	TArray<TArray<FGuid>> SegmentPrimitives;
	SegmentPrimitives.SetNum(Points.Num());

	ParallelFor(TEXT("UE::Doodle::HitTestEraseSegments"), Points.Num(), /*MinBatchSize*/4,
		[this, &Points, &Pressures, BrushRadius, &ViewTransform, &Canvas, &SegmentPrimitives](int32 InPointIndex)
		{
			const int32 StartIndex = FMath::Max(InPointIndex - 1, 0);
			const FVector2f SegmentStart = Points[StartIndex];
			const FVector2f SegmentEnd = Points[InPointIndex];
			const float Radius = BrushRadius * FMath::Max(Stroke.GetStrokeScale(Pressures[StartIndex]), Stroke.GetStrokeScale(Pressures[InPointIndex]));

			TArray<FGuid>& Primitives = SegmentPrimitives[InPointIndex];

			// A long segment is tested in pieces about as long as the eraser is wide, so that the boxes stay close to the area it erases
			const float PieceLength = FMath::Max(BrushRadius * 2.f, UE_KINDA_SMALL_NUMBER);
			const int32 PieceCount = FMath::Max(FMath::CeilToInt(FVector2f::Distance(SegmentStart, SegmentEnd) / PieceLength), 1);

			for (int32 PieceIndex = 0; PieceIndex < PieceCount; ++PieceIndex)
			{
				FBox2f LocalBox(ForceInit);
				LocalBox += ViewTransform.TransformPoint(FMath::Lerp(SegmentStart, SegmentEnd, static_cast<float>(PieceIndex) / PieceCount));
				LocalBox += ViewTransform.TransformPoint(FMath::Lerp(SegmentStart, SegmentEnd, static_cast<float>(PieceIndex + 1) / PieceCount));

				// The eraser stays round when the view box is stretched, so its radius is added after the transform
				LocalBox = LocalBox.ExpandBy(ViewTransform.TransformScalar(Radius));

				// Only shown geometry counts, so that erasing over what is already erased adds nothing
				Canvas.ForEachPrimitiveOverlapping(LocalBox,
					[&Primitives](const FGuid& InPrimitiveId)
					{
						Primitives.AddUnique(InPrimitiveId);
						return true;
					});
			}
		});

	return SegmentPrimitives;
}

void FSlateEraseTool::Erase(const FSlateToolContext& InContext)
{
	const TArray<TArray<FGuid>> SegmentPrimitives = HitTestSegments(InContext);

	TMap<FGuid, TArray<int32>> PrimitiveSegments;
	for (int32 SegmentIndex = 0; SegmentIndex < SegmentPrimitives.Num(); ++SegmentIndex)
	{
		for (const FGuid& PrimitiveId : SegmentPrimitives[SegmentIndex])
		{
			PrimitiveSegments.FindOrAdd(PrimitiveId).Add(SegmentIndex);
		}
	}

	TArray<float> StrokeScales;
	if (Stroke.HasPressure())
	{
		StrokeScales.Reserve(Stroke.GetPressures().Num());
		for (const float Pressure : Stroke.GetPressures())
		{
			StrokeScales.Add(Stroke.GetStrokeScale(Pressure));
		}
	}

	const TConstArrayView<FVector2f> Points = Stroke.GetPoints();

	// Each run of segments that follow on from each other over a primitive becomes one path, so that the gap is left alone where the eraser left the primitive and came back
	TArray<FErasePath> Paths;
	Paths.Reserve(PrimitiveSegments.Num());

	for (const TPair<FGuid, TArray<int32>>& Pair : PrimitiveSegments)
	{
		const TArray<int32>& SegmentIndices = Pair.Value;

		for (int32 RunStart = 0; RunStart < SegmentIndices.Num();)
		{
			int32 RunEnd = RunStart + 1;
			while (RunEnd < SegmentIndices.Num() && SegmentIndices[RunEnd] == SegmentIndices[RunEnd - 1] + 1)
			{
				++RunEnd;
			}

			const int32 FirstPointIndex = FMath::Max(SegmentIndices[RunStart] - 1, 0);
			const int32 PointCount = SegmentIndices[RunEnd - 1] - FirstPointIndex + 1;

			Paths.Add(FErasePath
				{
					.PrimitiveId = Pair.Key,
					.Points = TArray<FVector2f>(Points.Slice(FirstPointIndex, PointCount)),
					.Scales = StrokeScales.IsEmpty() ? TArray<float>() : TArray<float>(TConstArrayView<float>(StrokeScales).Slice(FirstPointIndex, PointCount)),
				});

			RunStart = RunEnd;
		}
	}

	if (Paths.IsEmpty())
	{
		return;
	}

	InContext.Canvas.ModifyScenes(LOCTEXT("Erase", "Erase"),
		[this, &Paths](FDoodleScene& InScene)
		{
			return ErasePrimitives(InScene, EraserId, Paths, GetStyle());
		});
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
