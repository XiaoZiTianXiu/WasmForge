// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/DoodleSlateAreaDrawTool.h"
#include "DoodleScene.h"
#include "Tools/DoodleSlateTool.h"
#include "Tools/DoodleSlateToolContext.h"
#include "Tools/DoodleSlateToolFunctions.h"

namespace UE::Doodle
{

FSlateAreaDrawTool::FSlateAreaDrawTool(ESlateAreaDrawToolType InPrimitiveType, FSlateAreaDrawToolOptions InOptions)
	: Type(InPrimitiveType)
	, Options(InOptions)
{
}

void FSlateAreaDrawTool::OnStart(const FSlateToolContext& InContext)
{
	if (!InContext.Point.IsSet())
	{
		return;
	}

	FBrushStyle BrushStyle = InContext.Canvas.GetBrushStyle();
	BrushStyle.Color.A = Options.StrokeOpacity;

	FDoodleScene& SceneRef = InContext.Canvas.GetPreviewScene();

	StartPoint = *InContext.Point;
	Index = INDEX_NONE;

	switch (Type)
	{
	case ESlateAreaDrawToolType::Rectangle:
		Index = SceneRef.Rectangles.AddRectangle({
			.Point = StartPoint,
			.Size = FVector2f::ZeroVector,
			.FillOpacity = Options.FillOpacity,
			.BrushStyle = BrushStyle,
			.Desc = InContext.Canvas.CreatePrimitiveDesc(),
		});
		break;

	case ESlateAreaDrawToolType::Ellipse:
		Index = SceneRef.Ellipses.AddEllipse({
			.Center = StartPoint,
			.Radius = FVector2f::ZeroVector,
			.FillOpacity = Options.FillOpacity,
			.BrushStyle = BrushStyle,
			.Desc = InContext.Canvas.CreatePrimitiveDesc(),
		});
		break;

	case ESlateAreaDrawToolType::Triangle:
		Index = SceneRef.Triangles.AddTriangle({
			.Points = { StartPoint, StartPoint, StartPoint },
			.FillOpacity = Options.FillOpacity,
			.BrushStyle = BrushStyle,
			.Desc = InContext.Canvas.CreatePrimitiveDesc(),
		});
		break;

	case ESlateAreaDrawToolType::Line:
		Index = SceneRef.Lines.AddLine({
			.Start = StartPoint,
			.End = StartPoint,
			.BrushStyle = BrushStyle,
			.Desc = InContext.Canvas.CreatePrimitiveDesc(),
		});
		break;

	case ESlateAreaDrawToolType::Arrow:
		Index = SceneRef.Arrows.AddArrow({
			.Start = StartPoint,
			.End = StartPoint,
			.Properties = Options.bBidirectional ? EDoodleArrowProperties::Bidirectional : EDoodleArrowProperties::None,
			.BrushStyle = BrushStyle,
			.Desc = InContext.Canvas.CreatePrimitiveDesc(),
		});
		break;

	default:
		Index = INDEX_NONE;
		break;
	}

	if (Index != INDEX_NONE)
	{
		SceneRef.MarkDirty();
	}
}

void FSlateAreaDrawTool::OnUpdate(const FSlateToolContext& InContext)
{
	if (Index == INDEX_NONE || !InContext.Point.IsSet())
	{
		return;
	}

	const FVector2f UpdatePoint = *InContext.Point;

	FDoodleScene& SceneRef = InContext.Canvas.GetPreviewScene();

	switch (Type)
	{
	case ESlateAreaDrawToolType::Rectangle:
		if (FMath::IsWithin(Index, 0, SceneRef.Rectangles.Num()))
		{
			// Start point of the rectangle should change if EndPoint is less than StartPoint
			const FVector2f NewPoint = FVector2f(FMath::Min(StartPoint.X, UpdatePoint.X), FMath::Min(StartPoint.Y, UpdatePoint.Y));
			const FVector2f NewSize  = (UpdatePoint - StartPoint).GetAbs();

			FVector2f& Point = SceneRef.Rectangles.GetPointsMutable()[Index];
			FVector2f& Size  = SceneRef.Rectangles.GetSizesMutable()[Index];

			if (!Point.Equals(NewPoint) || !Size.Equals(NewSize))
			{
				Point = NewPoint;
				Size  = NewSize;
				SceneRef.MarkDirty();
			}
		}
		break;

	case ESlateAreaDrawToolType::Ellipse:
		if (FMath::IsWithin(Index, 0, SceneRef.Ellipses.Num()))
		{
			// Top left point in the rectangle encompassing the ellipse.
			const FVector2f TopLeft = FVector2f(FMath::Min(StartPoint.X, UpdatePoint.X), FMath::Min(StartPoint.Y, UpdatePoint.Y));
			const FVector2f Size = (UpdatePoint - StartPoint).GetAbs();

			const FVector2f NewRadius = Size * 0.5f;
			const FVector2f NewCenter = TopLeft + NewRadius;

			FVector2f& Center = SceneRef.Ellipses.GetCentersMutable()[Index];
			FVector2f& Radius = SceneRef.Ellipses.GetRadiiMutable()[Index];

			if (!Center.Equals(NewCenter) || !Radius.Equals(NewRadius))
			{
				Center = NewCenter;
				Radius = NewRadius;
				SceneRef.MarkDirty();
			}
		}
		break;

	case ESlateAreaDrawToolType::Triangle:
		if (FMath::IsWithin(Index, 0, SceneRef.Triangles.Num()))
		{
			// Top left point in the rectangle encompassing the triangle.
			const FVector2f TopLeft  = FVector2f(FMath::Min(StartPoint.X, UpdatePoint.X), FMath::Min(StartPoint.Y, UpdatePoint.Y));
			const FVector2f Size = (UpdatePoint - StartPoint).GetAbs();

			const FVector2f NewPoints[3] = {
				{ TopLeft.X + 0.5f * Size.X, TopLeft.Y },
				{ TopLeft.X, TopLeft.Y + Size.Y },
				{ TopLeft.X + Size.X, TopLeft.Y + Size.Y }
			};
			const TArrayView<FVector2f> Points = SceneRef.Triangles.GetPointsMutable(Index);

			if (ensure(Points.Num() == 3))
			{
				bool bDirty = false;
				for (int32 PointIndex = 0; PointIndex < 3; ++PointIndex)
				{
					if (!Points[PointIndex].Equals(NewPoints[PointIndex]))
					{
						Points[PointIndex] = NewPoints[PointIndex];
						bDirty = true;
					}
				}
				if (bDirty)
				{
					SceneRef.MarkDirty();
				}
			}
		}
		break;

	case ESlateAreaDrawToolType::Line:
		if (FMath::IsWithin(Index, 0, SceneRef.Lines.Num()))
		{
			FVector2f& EndPoint = SceneRef.Lines.GetPointsMutable(Index)[1];

			if (!EndPoint.Equals(UpdatePoint))
			{
				EndPoint = UpdatePoint;
				SceneRef.MarkDirty();
			}
		}
		break;

	case ESlateAreaDrawToolType::Arrow:
		if (FMath::IsWithin(Index, 0, SceneRef.Arrows.Num()))
		{
			FVector2f& EndPoint = SceneRef.Arrows.GetPointsMutable(Index)[1];

			if (!EndPoint.Equals(UpdatePoint))
			{
				EndPoint = UpdatePoint;
				SceneRef.MarkDirty();
			}
		}
		break;

	default:
		break;
	}
}

void FSlateAreaDrawTool::OnCommit(const FSlateToolContext& InContext)
{
}

void FSlateAreaDrawTool::OnEnd(const FSlateToolContext& InContext)
{
	Index = INDEX_NONE;
}

int32 FSlateAreaDrawTool::OnPaint(const FSlateToolPaintArgs& InArgs) const
{
	return PaintBrushCursor(InArgs);
}

EMouseCursor::Type FSlateAreaDrawTool::OnCursorQuery() const
{
	return EMouseCursor::None;
}

} // UE::Doodle
