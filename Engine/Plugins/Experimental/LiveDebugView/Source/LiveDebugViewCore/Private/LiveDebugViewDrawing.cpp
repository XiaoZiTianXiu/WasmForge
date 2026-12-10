// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewDrawing.h"

#include "CanvasItem.h"
#include "DrawDebugHelpers.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

namespace UE::LiveDebugView
{

namespace Private
{

constexpr float ScreenMargin = 20.0f;
constexpr float CellPadding = 10.0f;
constexpr EScreenAnchor ErrorOnlyAnchor = EScreenAnchor::TopRight;

/** One line of text; clipped at the canvas edge rather than wrapped, since layout measures it unwrapped. */
void DrawShadowedText(UCanvas& Canvas, const UFont& Font, const FString& Text, float X, float Y, const FColor& Color)
{
	FFontRenderInfo RenderInfo;
	RenderInfo.bClipText = true;
	Canvas.SetDrawColor(FColor::Black);
	Canvas.DrawText(&Font, Text, X + 1.0f, Y + 1.0f, 1.0f, 1.0f, RenderInfo);
	Canvas.SetDrawColor(Color);
	Canvas.DrawText(&Font, Text, X, Y, 1.0f, 1.0f, RenderInfo);
}

/** Text with line breaks turned into spaces; each table line is drawn one LineHeight tall. */
FString SingleLine(FString Text)
{
	Text.ReplaceCharInline(TEXT('\r'), TEXT(' '));
	Text.ReplaceCharInline(TEXT('\n'), TEXT(' '));
	return Text;
}

/** Clips long values (paths, exported structs) so one column can't fill the screen. */
FString ClipCell(const FString& Text)
{
	return SingleLine(ClipTableText(Text));
}

float TextWidth(UCanvas& Canvas, const UFont& Font, const FString& Text)
{
	float Width = 0.0f;
	float Height = 0.0f;
	Canvas.StrLen(&Font, Text, Width, Height);
	return Width;
}

/** The first error and how many more there are; empty without errors. */
FString ErrorSummary(const FViewResult& Result)
{
	if (Result.Errors.IsEmpty())
	{
		return FString();
	}
	return Result.Errors.Num() > 1 ? FString::Printf(TEXT("%s  (+%d more, see list_views)"), *ClipCell(Result.Errors[0]), Result.Errors.Num() - 1) : ClipCell(Result.Errors[0]);
}

/** Top left of a block stacked at Anchor, kept inside the screen margin horizontally; advances AnchorOffset past it. */
FVector2D PlaceBlock(const UCanvas& Canvas, EScreenAnchor Anchor, float& AnchorOffset, float Width, float Height)
{
	const bool bRight = Anchor == EScreenAnchor::TopRight || Anchor == EScreenAnchor::BottomRight;
	const bool bBottom = Anchor == EScreenAnchor::BottomLeft || Anchor == EScreenAnchor::BottomRight;
	const float Left = bRight ? FMath::Max(ScreenMargin, Canvas.ClipX - Width - ScreenMargin) : ScreenMargin;
	const float Top = bBottom ? Canvas.ClipY - AnchorOffset - Height : AnchorOffset;
	AnchorOffset += Height + CellPadding;
	return FVector2D(Left, Top);
}

void DrawBackground(UCanvas& Canvas, const FVector2D& TopLeft, float Width, float Height)
{
	FCanvasTileItem Background(TopLeft, FVector2D(Width, Height), FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
	Background.BlendMode = SE_BLEND_Translucent;
	Canvas.DrawItem(Background);
}

void DrawResultOnCanvas(UCanvas& Canvas, const UFont& Font, float LineHeight, TMap<EScreenAnchor, float>& AnchorOffsets, const FViewResult& Result)
{
	for (const FShape& Shape : Result.Shapes)
	{
		if (Shape.Type != EShapeType::Text)
		{
			continue;
		}
		const FVector ScreenLocation = Canvas.Project(Shape.A);
		if (ScreenLocation.Z <= 0.0)
		{
			continue;
		}
		float Width = 0.0f;
		float Height = 0.0f;
		Canvas.StrLen(&Font, Shape.Text, Width, Height);
		DrawShadowedText(Canvas, Font, Shape.Text, ScreenLocation.X - Width * 0.5f, ScreenLocation.Y - Height * 0.5f, Shape.Color);
	}

	const FString ErrorLine = ErrorSummary(Result);
	const bool bShowError = !ErrorLine.IsEmpty();

	if (Result.Tables.IsEmpty() && bShowError)
	{
		const float Width = TextWidth(Canvas, Font, ErrorLine) + CellPadding;
		const float Height = LineHeight + CellPadding;
		const FVector2D TopLeft = PlaceBlock(Canvas, ErrorOnlyAnchor, AnchorOffsets.FindOrAdd(ErrorOnlyAnchor, ScreenMargin), Width, Height);
		DrawBackground(Canvas, TopLeft, Width, Height);
		DrawShadowedText(Canvas, Font, ErrorLine, TopLeft.X + CellPadding * 0.5f, TopLeft.Y + CellPadding * 0.5f, FColor::Red);
		return;
	}

	for (const FTableResult& Table : Result.Tables)
	{
		float& AnchorOffset = AnchorOffsets.FindOrAdd(Table.Anchor, ScreenMargin);

		// Rows past what fits below this anchor's earlier tables are hidden, keeping a line to say so.
		const int32 TotalRows = Table.Cells.Num() + Table.NumOmittedRows;
		const int32 FixedLines = 2 + (bShowError ? 1 : 0);
		const int32 LinesFit = FMath::FloorToInt32((Canvas.ClipY - AnchorOffset - ScreenMargin - CellPadding) / LineHeight);
		if (LinesFit < FixedLines + (TotalRows > 0 ? 1 : 0))
		{
			continue;
		}
		const int32 RowsFit = LinesFit - FixedLines;
		int32 RowsDrawn = FMath::Min3(TotalRows, MaxTableRowsDrawn, RowsFit);
		if (RowsDrawn < TotalRows && RowsDrawn == RowsFit)
		{
			RowsDrawn = FMath::Max(0, RowsDrawn - 1);
		}
		const int32 RowsHidden = TotalRows - RowsDrawn;

		TArray<int32> DrawnRows;
		DrawnRows.Reserve(RowsDrawn);
		for (int32 RowIndex = 0; RowIndex < RowsDrawn; ++RowIndex)
		{
			DrawnRows.Add(RowIndex);
		}
		if (Table.bHasTotalRow && RowsHidden > 0 && !DrawnRows.IsEmpty())
		{
			DrawnRows.Last() = Table.Cells.Num() - 1;
		}

		// Clipped once up front so widths and drawing agree.
		TArray<TArray<FString>> CellTexts;
		CellTexts.SetNum(DrawnRows.Num());
		for (int32 DrawnIndex = 0; DrawnIndex < DrawnRows.Num(); ++DrawnIndex)
		{
			for (const FTableCell& Cell : Table.Cells[DrawnRows[DrawnIndex]])
			{
				CellTexts[DrawnIndex].Add(ClipCell(Cell.Text));
			}
		}

		TArray<float> ColumnWidths;
		for (const FString& Header : Table.Headers)
		{
			ColumnWidths.Add(TextWidth(Canvas, Font, ClipCell(Header)));
		}
		for (const TArray<FString>& Row : CellTexts)
		{
			for (int32 ColumnIndex = 0; ColumnIndex < Row.Num() && ColumnIndex < ColumnWidths.Num(); ++ColumnIndex)
			{
				ColumnWidths[ColumnIndex] = FMath::Max(ColumnWidths[ColumnIndex], TextWidth(Canvas, Font, Row[ColumnIndex]));
			}
		}

		// Columns past the right edge of the screen are hidden, always keeping the first.
		const float MaxTableWidth = Canvas.ClipX - 2.0f * ScreenMargin - CellPadding;
		float TableWidth = 0.0f;
		int32 ColumnsDrawn = 0;
		for (; ColumnsDrawn < ColumnWidths.Num(); ++ColumnsDrawn)
		{
			const float NextWidth = TableWidth + ColumnWidths[ColumnsDrawn] + CellPadding;
			if (ColumnsDrawn > 0 && NextWidth > MaxTableWidth)
			{
				break;
			}
			TableWidth = NextWidth;
		}
		const int32 ColumnsHidden = ColumnWidths.Num() - ColumnsDrawn;
		ColumnWidths.SetNum(ColumnsDrawn);

		const int32 CandidateRows = TotalRows - (Table.bHasTotalRow ? 1 : 0);
		FString Title = FString::Printf(TEXT("%s  (%d/%d)"), *SingleLine(Table.Title), CandidateRows, Result.CandidateCount);
		if (ColumnsHidden > 0)
		{
			Title += FString::Printf(TEXT("  +%d more columns"), ColumnsHidden);
		}
		const FString MoreRowsLine = RowsHidden > 0 ? FString::Printf(TEXT("... +%d more rows"), RowsHidden) : FString();

		TableWidth = FMath::Max(FMath::Max3(TableWidth, TextWidth(Canvas, Font, Title), TextWidth(Canvas, Font, ErrorLine)), TextWidth(Canvas, Font, MoreRowsLine)) + CellPadding;
		const int32 LineCount = FixedLines + RowsDrawn + (RowsHidden > 0 ? 1 : 0);
		const float TableHeight = LineCount * LineHeight + CellPadding;

		const FVector2D TopLeft = PlaceBlock(Canvas, Table.Anchor, AnchorOffset, TableWidth, TableHeight);
		DrawBackground(Canvas, TopLeft, TableWidth, TableHeight);

		const float TextLeft = TopLeft.X + CellPadding * 0.5f;
		float Y = TopLeft.Y + CellPadding * 0.5f;
		DrawShadowedText(Canvas, Font, Title, TextLeft, Y, FColor::Cyan);
		Y += LineHeight;

		if (bShowError)
		{
			DrawShadowedText(Canvas, Font, ErrorLine, TextLeft, Y, FColor::Red);
			Y += LineHeight;
		}

		float X = TextLeft;
		for (int32 ColumnIndex = 0; ColumnIndex < ColumnWidths.Num(); ++ColumnIndex)
		{
			DrawShadowedText(Canvas, Font, ClipCell(Table.Headers[ColumnIndex]), X, Y, FColor::Yellow);
			X += ColumnWidths[ColumnIndex] + CellPadding;
		}
		Y += LineHeight;

		for (int32 DrawnIndex = 0; DrawnIndex < DrawnRows.Num(); ++DrawnIndex)
		{
			X = TextLeft;
			const TArray<FTableCell>& Cells = Table.Cells[DrawnRows[DrawnIndex]];
			for (int32 ColumnIndex = 0; ColumnIndex < Cells.Num() && ColumnIndex < ColumnWidths.Num(); ++ColumnIndex)
			{
				DrawShadowedText(Canvas, Font, CellTexts[DrawnIndex][ColumnIndex], X, Y, Cells[ColumnIndex].Color);
				X += ColumnWidths[ColumnIndex] + CellPadding;
			}
			Y += LineHeight;
		}

		if (RowsHidden > 0)
		{
			DrawShadowedText(Canvas, Font, MoreRowsLine, TextLeft, Y, FColor::Silver);
		}
	}
}

} // namespace Private

void DrawShapes(const UWorld& InWorld, const FViewResult& Result)
{
	const UWorld* World = &InWorld;
	for (const FShape& Shape : Result.Shapes)
	{
		switch (Shape.Type)
		{
		case EShapeType::Line:
			DrawDebugLine(World, Shape.A, Shape.B, Shape.Color, false, -1.0f, 0, Shape.Thickness);
			break;
		case EShapeType::Arrow:
		{
			const float ArrowSize = FMath::Clamp(static_cast<float>(FVector::Dist(Shape.A, Shape.B)) * 0.1f, 20.0f, 80.0f);
			DrawDebugDirectionalArrow(World, Shape.A, Shape.B, ArrowSize, Shape.Color, false, -1.0f, 0, Shape.Thickness);
			break;
		}
		case EShapeType::Sphere:
			DrawDebugSphere(World, Shape.A, Shape.Radius, 16, Shape.Color, false, -1.0f, 0, Shape.Thickness);
			break;
		case EShapeType::Cone:
		{
			const float HalfAngleRadians = FMath::DegreesToRadians(Shape.HalfAngleDegrees);
			DrawDebugCone(World, Shape.A, Shape.B, Shape.Length, HalfAngleRadians, HalfAngleRadians, 16, Shape.Color, false, -1.0f, 0, Shape.Thickness);
			break;
		}
		case EShapeType::Circle:
			DrawDebugCircle(World, Shape.A, Shape.Radius, 64, Shape.Color, false, -1.0f, 0, Shape.Thickness, FVector(1.0, 0.0, 0.0), FVector(0.0, 1.0, 0.0), false);
			break;
		case EShapeType::Capsule:
			DrawDebugCapsule(World, Shape.A, Shape.Length, Shape.Radius, FRotator(Shape.B.X, Shape.B.Y, Shape.B.Z).Quaternion(), Shape.Color, false, -1.0f, 0, Shape.Thickness);
			break;
		case EShapeType::Box:
			DrawDebugBox(World, Shape.A, Shape.Extent, FRotator(Shape.B.X, Shape.B.Y, Shape.B.Z).Quaternion(), Shape.Color, false, -1.0f, 0, Shape.Thickness);
			break;
		case EShapeType::Point:
			DrawDebugPoint(World, Shape.A, Shape.Radius, Shape.Color, false, -1.0f, 0);
			break;
		default:
			// Text is drawn on the canvas by DrawResultsOnCanvas.
			break;
		}
	}
}

void DrawResultsOnCanvas(UCanvas& Canvas, TConstArrayView<const FViewResult*> Results)
{
	const UFont* Font = GEngine != nullptr ? GEngine->GetSmallFont() : nullptr;
	if (Font == nullptr || Results.IsEmpty())
	{
		return;
	}

	float LineHeight = 0.0f;
	{
		float UnusedWidth = 0.0f;
		Canvas.StrLen(Font, TEXT("Ag"), UnusedWidth, LineHeight);
		LineHeight += 2.0f;
	}

	TMap<EScreenAnchor, float> AnchorOffsets;
	for (const FViewResult* Result : Results)
	{
		if (Result != nullptr)
		{
			Private::DrawResultOnCanvas(Canvas, *Font, LineHeight, AnchorOffsets, *Result);
		}
	}

#if !UE_ENABLE_DEBUG_DRAWING
	// DrawDebug* helpers are compiled out here (e.g. Test builds), so say why lines and shapes are missing.
	const bool bHasWorldShapes = Results.ContainsByPredicate([](const FViewResult* Result)
	{
		return Result != nullptr && Result->Shapes.ContainsByPredicate([](const FShape& Shape) { return Shape.Type != EShapeType::Text; });
	});
	if (bHasWorldShapes)
	{
		const float Y = Canvas.ClipY - Private::ScreenMargin - LineHeight;
		Private::DrawShadowedText(Canvas, *Font, TEXT("Live Debug View: world shapes aren't drawn in this build (debug drawing is compiled out); tables and labels still are."), Private::ScreenMargin, Y, FColor::Yellow);
	}
#endif
}

} // namespace UE::LiveDebugView
