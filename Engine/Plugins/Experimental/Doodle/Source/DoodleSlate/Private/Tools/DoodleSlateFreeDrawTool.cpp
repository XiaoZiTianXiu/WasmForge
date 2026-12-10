// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/DoodleSlateFreeDrawTool.h"
#include "Containers/ArrayView.h"
#include "DoodleScene.h"
#include "Geometry/DoodleGeoSmoothing.h"
#include "Math/UnrealMathUtility.h"
#include "Tools/DoodleSlateTool.h"
#include "Tools/DoodleSlateToolContext.h"
#include "Tools/DoodleSlateToolFunctions.h"

namespace UE::Doodle
{

FSlateFreeDrawTool::FSlateFreeDrawTool(ESlateFreeDrawToolType InType, FSlateFreeDrawToolOptions InOptions)
	: Type(InType)
	, Options(MoveTemp(InOptions))
{
}

void FSlateFreeDrawTool::OnStart(const FSlateToolContext& InContext)
{
	FBrushStyle BrushStyle = InContext.Canvas.GetBrushStyle();
	BrushStyle.Color.A = Options.StrokeOpacity;

	if (!RawStroke.Start(InContext, FSlateStrokeStartParams{ .BrushSize = BrushStyle.Size, .SizeCurve = &Options.PressureSizeCurve }))
	{
		return;
	}

	FDoodleScene& SceneRef = InContext.Canvas.GetPreviewScene();

	const float StrokeScale = RawStroke.GetStrokeScale(RawStroke.GetPressures()[0]);
	StrokeTipWidth = BrushStyle.Size * StrokeScale;

	// Without pressure, the stroke stays at the brush size
	TArray<float> StrokeScales;
	if (RawStroke.HasPressure())
	{
		StrokeScales.Add(StrokeScale);
	}

	switch (Type)
	{
	case ESlateFreeDrawToolType::Freeform:
		Index = SceneRef.FreeLines.AddFreeLine({
			.Stroke = { .Points = { *InContext.Point }, .Scales = MoveTemp(StrokeScales) },
			.BrushStyle = BrushStyle,
			.Desc = InContext.Canvas.CreatePrimitiveDesc(),
		});
		break;

	case ESlateFreeDrawToolType::Lasso:
		Index = SceneRef.Lassos.AddLasso({
			.Stroke = { .Points = { *InContext.Point }, .Scales = MoveTemp(StrokeScales) },
			.FillOpacity = Options.FillOpacity,
			.BrushStyle = BrushStyle,
			.Desc = InContext.Canvas.CreatePrimitiveDesc(),
		});
		break;

	default:
		return;
	}

	if (Index == INDEX_NONE)
	{
		return;
	}

	// The smoothing keeps what it built last update, so a new stroke has to start it from nothing
	for (TArray<FVector2f>& PassOutput : SmoothedPoints)
	{
		PassOutput.Reset();
	}
	for (TArray<float>& PassOutput : SmoothedPressures)
	{
		PassOutput.Reset();
	}

	SceneRef.MarkDirty();
}

void FSlateFreeDrawTool::OnUpdate(const FSlateToolContext& InContext)
{
	if (!FMath::IsWithin(Index, 0, GetPrimitiveCount(InContext)))
	{
		return;
	}

	// Only the tail from the first changed point needs smoothing again
	const int32 FirstChangedRawPointIndex = RawStroke.AddContextPoints(InContext);
	if (FirstChangedRawPointIndex != INDEX_NONE)
	{
		RebuildSmoothedPoints(InContext, FirstChangedRawPointIndex);
	}
}

void FSlateFreeDrawTool::OnCommit(const FSlateToolContext& InContext)
{
	if (!FMath::IsWithin(Index, 0, GetPrimitiveCount(InContext)))
	{
		return;
	}

	// Late packets still belong to the stroke
	const int32 FirstChangedRawPointIndex = RawStroke.AddContextPoints(InContext);
	if (FirstChangedRawPointIndex != INDEX_NONE)
	{
		RebuildSmoothedPoints(InContext, FirstChangedRawPointIndex);
	}
}

void FSlateFreeDrawTool::OnEnd(const FSlateToolContext& InContext)
{
	Index = INDEX_NONE;

	RawStroke.Reset();
	SmoothedStrokeScales.Empty();
	for (TArray<FVector2f>& PassOutput : SmoothedPoints)
	{
		PassOutput.Empty();
	}
	for (TArray<float>& PassOutput : SmoothedPressures)
	{
		PassOutput.Empty();
	}
}

int32 FSlateFreeDrawTool::OnPaint(const FSlateToolPaintArgs& InArgs) const
{
	// Only a stroke being drawn shows its pressure width
	return PaintBrushCursor(InArgs, Index != INDEX_NONE ? TOptional<float>(StrokeTipWidth) : TOptional<float>());
}

EMouseCursor::Type FSlateFreeDrawTool::OnCursorQuery() const
{
	return EMouseCursor::None;
}

int32 FSlateFreeDrawTool::GetPrimitiveCount(const FSlateToolContext& InContext) const
{
	FDoodleScene& SceneRef = InContext.Canvas.GetPreviewScene();

	switch (Type)
	{
	case ESlateFreeDrawToolType::Freeform:
		return SceneRef.FreeLines.Num();

	case ESlateFreeDrawToolType::Lasso:
		return SceneRef.Lassos.Num();

	default:
		break;
	}
	return 0;
}

void FSlateFreeDrawTool::RebuildSmoothedPoints(const FSlateToolContext& InContext, int32 InUnchangedRawPointCount)
{
	if (!FMath::IsWithin(Index, 0, GetPrimitiveCount(InContext)))
	{
		return;
	}

	SmoothPoints(RawStroke.GetPoints(), InUnchangedRawPointCount, SmoothedPoints);
	const TConstArrayView<FVector2f> Result = SmoothedPoints[SmoothIterations - 1];

	// Without pressure or a curve, the stroke stays at the brush size
	TConstArrayView<float> ResultStrokeScales;
	if (RawStroke.HasPressure())
	{
		SmoothPointScalars(RawStroke.GetPressures(), InUnchangedRawPointCount, SmoothedPressures);
		SmoothedStrokeScales.Reset(SmoothedPressures[SmoothIterations - 1].Num());
		for (const float Pressure : SmoothedPressures[SmoothIterations - 1])
		{
			SmoothedStrokeScales.Add(RawStroke.GetStrokeScale(Pressure));
		}
		ResultStrokeScales = SmoothedStrokeScales;
	}

	StrokeTipWidth = RawStroke.GetBrushSize() * (ResultStrokeScales.IsEmpty() ? 1.f : ResultStrokeScales.Last());

	FDoodleScene& SceneRef = InContext.Canvas.GetPreviewScene();

	switch (Type)
	{
	case ESlateFreeDrawToolType::Freeform:
		SceneRef.FreeLines.SetPoints(Index, Result, ResultStrokeScales);
		break;

	case ESlateFreeDrawToolType::Lasso:
		SceneRef.Lassos.SetPoints(Index, Result, ResultStrokeScales);
		break;

	default:
		return;
	}

	SceneRef.MarkDirty();
}

} // UE::Doodle
