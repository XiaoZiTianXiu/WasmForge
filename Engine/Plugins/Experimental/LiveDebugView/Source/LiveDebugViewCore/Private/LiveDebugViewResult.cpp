// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewResult.h"

#include "Serialization/Archive.h"

namespace UE::LiveDebugView
{

namespace Private
{
	constexpr uint8 DrawableVersion = 5;
	constexpr int32 MaxSerializedErrors = 5;
	constexpr int32 MaxSerializedShapes = 20000;
	constexpr int32 MinSerializedShapeBytes = sizeof(uint8) + 2 * sizeof(FVector3f) + 4 * sizeof(float) + sizeof(FColor);
	constexpr int32 MinSerializedStringBytes = sizeof(int32);
	constexpr int32 MinSerializedCellBytes = MinSerializedStringBytes + sizeof(FColor);

	int64 BytesRemaining(FArchive& Ar)
	{
		return Ar.TotalSize() - Ar.Tell();
	}

	/** Serializes an element count; on load, fails the archive when it's negative, over MaxNum or more than the remaining bytes can hold. */
	bool SerializeCount(FArchive& Ar, int32& Num, int32 MaxNum, int32 MinBytesPerElement)
	{
		Ar << Num;
		if (Ar.IsLoading() && !Ar.IsError() && (Num < 0 || Num > MaxNum || static_cast<int64>(Num) * MinBytesPerElement > BytesRemaining(Ar)))
		{
			Ar.SetError();
		}
		return !Ar.IsError();
	}

	/** FString's loader allocates whatever length the data claims, so the length is checked against the remaining bytes first. */
	bool SerializeString(FArchive& Ar, FString& Value)
	{
		if (Ar.IsLoading())
		{
			const int64 Start = Ar.Tell();
			int32 SaveNum = 0;
			Ar << SaveNum;
			// Negative lengths count UTF-16 code units, positive ones ANSI characters.
			const int64 Bytes = SaveNum < 0 ? -static_cast<int64>(SaveNum) * static_cast<int64>(sizeof(UTF16CHAR)) : SaveNum;
			if (Ar.IsError() || Bytes > BytesRemaining(Ar))
			{
				Ar.SetError();
				return false;
			}
			Ar.Seek(Start);
		}
		Ar << Value;
		return !Ar.IsError();
	}

	bool SerializeStrings(FArchive& Ar, TArray<FString>& Values, int32 MaxNum)
	{
		int32 Num = Values.Num();
		if (!SerializeCount(Ar, Num, MaxNum, MinSerializedStringBytes))
		{
			return false;
		}
		if (Ar.IsLoading())
		{
			Values.SetNum(Num);
		}
		for (FString& Value : Values)
		{
			if (!SerializeString(Ar, Value))
			{
				return false;
			}
		}
		return true;
	}

	/** On save, writes only the rows a client draws, with clipped text, and how many were left out. */
	bool SerializeTableRows(FArchive& Ar, FTableResult& Table)
	{
		if (Ar.IsLoading())
		{
			int32 RowCount = 0;
			if (!SerializeCount(Ar, RowCount, MaxTableRowsDrawn + 1, sizeof(int32)))
			{
				return false;
			}
			Table.Cells.SetNum(RowCount);
			for (TArray<FTableCell>& Cells : Table.Cells)
			{
				int32 CellCount = 0;
				if (!SerializeCount(Ar, CellCount, MAX_int32, MinSerializedCellBytes))
				{
					return false;
				}
				Cells.SetNum(CellCount);
				for (FTableCell& Cell : Cells)
				{
					if (!SerializeString(Ar, Cell.Text))
					{
						return false;
					}
					Ar << Cell.Color;
				}
			}
			Ar << Table.NumOmittedRows;
			if (Table.NumOmittedRows < 0)
			{
				Ar.SetError();
			}
			return !Ar.IsError();
		}

		const int32 TotalRows = Table.Cells.Num();
		const bool bKeepsTotalRow = Table.bHasTotalRow && TotalRows > MaxTableRowsDrawn + 1;
		int32 RowCount = FMath::Min(TotalRows, MaxTableRowsDrawn + (Table.bHasTotalRow ? 1 : 0));
		Ar << RowCount;
		for (int32 RowIndex = 0; RowIndex < RowCount; ++RowIndex)
		{
			const bool bTotalRow = bKeepsTotalRow && RowIndex == RowCount - 1;
			const TArray<FTableCell>& Cells = Table.Cells[bTotalRow ? TotalRows - 1 : RowIndex];
			int32 CellCount = Cells.Num();
			Ar << CellCount;
			for (const FTableCell& Cell : Cells)
			{
				FString Text = ClipTableText(Cell.Text);
				FColor Color = Cell.Color;
				Ar << Text << Color;
			}
		}
		int32 NumOmittedRows = Table.NumOmittedRows + TotalRows - RowCount;
		Ar << NumOmittedRows;
		return !Ar.IsError();
	}

	/** Both directions; saving never modifies Result (non-const only to share code with loading). */
	void SerializeDrawableImpl(FArchive& Ar, FViewResult& Result, int32 MaxShapes, const FString& TruncationNote)
	{
		const bool bLoading = Ar.IsLoading();

		if (bLoading && Ar.TotalSize() < 0)
		{
			Ar.SetError();
			return;
		}

		uint8 Version = Private::DrawableVersion;
		Ar << Version;
		if (Version != Private::DrawableVersion)
		{
			Ar.SetError();
			return;
		}

		const bool bCutShapes = !bLoading && Result.Shapes.Num() > MaxShapes;
		int32 ShapeCount = bCutShapes ? MaxShapes : Result.Shapes.Num();
		if (!SerializeCount(Ar, ShapeCount, Private::MaxSerializedShapes, Private::MinSerializedShapeBytes))
		{
			return;
		}
		if (bLoading)
		{
			Result.Shapes.SetNum(ShapeCount);
		}

		for (int32 ShapeIndex = 0; ShapeIndex < ShapeCount; ++ShapeIndex)
		{
			FShape& Shape = Result.Shapes[ShapeIndex];
			uint8 Type = static_cast<uint8>(Shape.Type);
			Ar << Type;
			if (Type > static_cast<uint8>(EShapeType::Text))
			{
				Ar.SetError();
				return;
			}

			// Single precision halves the payload and is plenty for debug drawing.
			FVector3f A(Shape.A);
			FVector3f B(Shape.B);
			Ar << A;
			Ar << B;
			float Radius = Shape.Radius;
			float Length = Shape.Length;
			float HalfAngleDegrees = Shape.HalfAngleDegrees;
			float Thickness = Shape.Thickness;
			FColor Color = Shape.Color;
			Ar << Radius << Length << HalfAngleDegrees << Thickness << Color;
			if (bLoading)
			{
				Shape.Type = static_cast<EShapeType>(Type);
				Shape.A = FVector(A);
				Shape.B = FVector(B);
				Shape.Radius = Radius;
				Shape.Length = Length;
				Shape.HalfAngleDegrees = HalfAngleDegrees;
				Shape.Thickness = Thickness;
				Shape.Color = Color;
			}
			if (static_cast<EShapeType>(Type) == EShapeType::Text)
			{
				if (!SerializeString(Ar, Shape.Text))
				{
					return;
				}
			}
			else if (static_cast<EShapeType>(Type) == EShapeType::Box)
			{
				FVector3f Extent(Shape.Extent);
				Ar << Extent;
				if (bLoading)
				{
					Shape.Extent = FVector(Extent);
				}
			}
		}

		// The saver writes no more tables than the loader accepts, so an oversized result loses tables rather than being dropped whole.
		int32 TableCount = FMath::Min(Result.Tables.Num(), MaxTablesPerResult);
		if (!SerializeCount(Ar, TableCount, MaxTablesPerResult, sizeof(int32)))
		{
			return;
		}
		if (bLoading)
		{
			Result.Tables.SetNum(TableCount);
		}

		for (int32 TableIndex = 0; TableIndex < TableCount; ++TableIndex)
		{
			FTableResult& Table = Result.Tables[TableIndex];
			uint8 Anchor = static_cast<uint8>(Table.Anchor);
			if (!SerializeString(Ar, Table.Title))
			{
				return;
			}
			Ar << Anchor;
			if (bLoading)
			{
				Table.Anchor = static_cast<EScreenAnchor>(FMath::Min<uint8>(Anchor, static_cast<uint8>(EScreenAnchor::BottomRight)));
			}
			TArray<FString> ClippedHeaders;
			if (!bLoading)
			{
				ClippedHeaders.Reserve(Table.Headers.Num());
				for (const FString& Header : Table.Headers)
				{
					ClippedHeaders.Add(ClipTableText(Header));
				}
			}
			if (!SerializeStrings(Ar, bLoading ? Table.Headers : ClippedHeaders, MAX_int32) || !SerializeTableRows(Ar, Table))
			{
				return;
			}
			Ar << Table.bHasTotalRow;
		}

		if (bLoading)
		{
			if (!SerializeStrings(Ar, Result.Errors, Private::MaxSerializedErrors))
			{
				return;
			}
		}
		else
		{
			TArray<FString> Errors;
			if (bCutShapes)
			{
				Errors.Add(TruncationNote);
			}
			for (int32 ErrorIndex = 0; ErrorIndex < Result.Errors.Num() && Errors.Num() < Private::MaxSerializedErrors; ++ErrorIndex)
			{
				Errors.Add(Result.Errors[ErrorIndex]);
			}
			SerializeStrings(Ar, Errors, Private::MaxSerializedErrors);
		}

		Ar << Result.CandidateCount;
		bool bTruncated = Result.bTruncated || bCutShapes;
		Ar << bTruncated;
		if (bLoading)
		{
			Result.bTruncated = bTruncated;
		}
	}
}

void SerializeDrawable(FArchive& Ar, FViewResult& Result)
{
	Private::SerializeDrawableImpl(Ar, Result, Private::MaxSerializedShapes, FString());
}

void SaveDrawable(FArchive& Ar, const FViewResult& Result, int32 MaxShapes, const FString& TruncationNote)
{
	check(Ar.IsSaving());
	Private::SerializeDrawableImpl(Ar, const_cast<FViewResult&>(Result), FMath::Clamp(MaxShapes, 0, Private::MaxSerializedShapes), TruncationNote);
}

} // namespace UE::LiveDebugView
