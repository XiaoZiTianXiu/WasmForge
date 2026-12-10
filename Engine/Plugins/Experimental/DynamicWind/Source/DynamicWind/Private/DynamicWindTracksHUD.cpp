// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindTracksHUD.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Debug/DebugDrawService.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "HAL/CriticalSection.h"
#include "ShowFlags.h"
#include "Shared/DynamicWindCommon.h"

#if UE_ENABLE_DEBUG_DRAWING

#define LOCTEXT_NAMESPACE "DynamicWindTracksHUD"

static TCustomShowFlag<> GDynamicWindTracksShowFlag(
	TEXT("DynamicWindTracks"),
	/*DefaultEnabled*/ true,
	SFG_Developer,
	LOCTEXT("ShowFlagDisplayName", "Dynamic Wind Tracks"));

namespace DynamicWindTracksHUD
{
	static const TCHAR* const ShowFlagName = TEXT("DynamicWindTracks");

	static TAutoConsoleVariable<int32> CVarTracks(
		TEXT("DynamicWind.Debug.Tracks"),
		0,
		TEXT("On-screen track-slot occupancy readout.\n")
		TEXT("  0 = off\n")
		TEXT("  1 = pool occupancy bar only\n")
		TEXT("  2 = bar plus the per-asset table (Committed / Peak / Unmet)\n")
		TEXT("  3 = tier 2 plus the GPU pipeline stage counters and the pool audit (switches the cull, reconcile,\n")
		TEXT("      sweep and high-water passes to their debug permutations)"),
		ECVF_Default);

	static TAutoConsoleVariable<int32> CVarTracksMaxRows(
		TEXT("DynamicWind.Debug.Tracks.MaxRows"),
		10,
		TEXT("Maximum asset rows drawn in tier 2. Rows beyond this are summarised as a remainder line "
		     "rather than dropped, so the totals always reconcile."),
		ECVF_Default);

	static TAutoConsoleVariable<int32> CVarTracksSortBy(
		TEXT("DynamicWind.Debug.Tracks.SortBy"),
		0,
		TEXT("Row ordering: 0 = unmet descending (worst first), 1 = committed descending, 2 = name."),
		ECVF_Default);

	static FCriticalSection             GSnapshotLock;
	static FDynamicWindTracksSnapshot   GSnapshot;
	static FDelegateHandle              GDrawHandle;

	static constexpr float OriginX = 24.0f;
	static constexpr float OriginY = 96.0f;
	static constexpr float LineHeight = 14.0f;
	static constexpr float BarWidth = 420.0f;
	static constexpr float BarHeight = 10.0f;
	static constexpr float ColCommittedRight = 300.0f;
	static constexpr float ColMinRight = 350.0f;
	static constexpr float ColPeakRight = 400.0f;
	static constexpr float ColUnmetRight = 450.0f;
	static constexpr float ColMemoryRight = 530.0f;

	static constexpr int32 NameColumnWidthPx = 290;

	static const FLinearColor HeadingColor(0.85f, 0.90f, 1.00f);
	static const FLinearColor NormalColor(0.80f, 0.80f, 0.80f);
	static const FLinearColor GoodColor(0.35f, 0.90f, 0.45f);
	static const FLinearColor WarnColor(1.00f, 0.75f, 0.15f);
	static const FLinearColor BadColor(1.00f, 0.35f, 0.30f);
	static const FLinearColor BarBackColor(0.10f, 0.10f, 0.12f, 0.85f);
	static const FLinearColor CardinalColor(0.30f, 0.55f, 1.00f);
	static const FLinearColor ChunkColor(0.35f, 0.90f, 0.45f);

	static FLinearColor OccupancyColor(float Fraction)
	{
		if (Fraction < 0.75f)
		{
			return GoodColor;
		}
		return (Fraction < 0.95f) ? WarnColor : BadColor;
	}

	static void DrawLine(UCanvas* Canvas, const UFont* Font, float X, float Y, const FString& Text,
		const FLinearColor& Color)
	{
		FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Text), Font, Color);
		Item.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(Item);
	}

	static void DrawRightAligned(UCanvas* Canvas, const UFont* Font, float RightEdge, float Y,
		const FString& Text, const FLinearColor& Color)
	{
		const float Width = float(Font->GetStringSize(*Text));
		DrawLine(Canvas, Font, RightEdge - Width, Y, Text, Color);
	}

	static FString FitNameColumn(const UFont* Font, const FName& Name)
	{
		FString Text = Name.IsNone() ? FString(TEXT("(unnamed)")) : Name.ToString();
		if (Font->GetStringSize(*Text) <= NameColumnWidthPx)
		{
			return Text;
		}

		while (Text.Len() > 4 && Font->GetStringSize(*(FString(TEXT("..")) + Text)) > NameColumnWidthPx)
		{
			Text = Text.RightChop(1);
		}
		return FString(TEXT("..")) + Text;
	}

	static void DrawSpanMap(UCanvas* Canvas, float X, float Y, uint32 Watermark,
		const TArray<FDynamicWindTracksSpan>& Spans)
	{
		FCanvasTileItem Back(FVector2D(X, Y), FVector2D(BarWidth, BarHeight), BarBackColor);
		Back.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Back);

		if (Watermark == 0)
		{
			return;
		}

		const float UnitsToPixels = BarWidth / float(Watermark);

		for (const FDynamicWindTracksSpan& Span : Spans)
		{
			const float Left = FMath::Clamp(float(Span.Offset) * UnitsToPixels, 0.0f, BarWidth);
			const float Width = FMath::Max(float(Span.Size) * UnitsToPixels, 1.0f);
			const float Clipped = FMath::Min(Width, BarWidth - Left);
			if (Clipped <= 0.0f)
			{
				continue;
			}

			FCanvasTileItem Tile(FVector2D(X + Left, Y), FVector2D(Clipped, BarHeight),
				Span.bIsCardinal ? CardinalColor : ChunkColor);
			Tile.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Tile);
		}
	}

	static void DrawBar(UCanvas* Canvas, float X, float Y, float Fraction)
	{
		const float Clamped = FMath::Clamp(Fraction, 0.0f, 1.0f);

		FCanvasTileItem Back(FVector2D(X, Y), FVector2D(BarWidth, BarHeight), BarBackColor);
		Back.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Back);

		if (Clamped > 0.0f)
		{
			FCanvasTileItem Fill(FVector2D(X, Y), FVector2D(BarWidth * Clamped, BarHeight),
				OccupancyColor(Clamped));
			Fill.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Fill);
		}
	}

	static FString FormatBytes(uint64 Bytes)
	{
		if (Bytes == 0)
		{
			return TEXT("-");
		}
		if (Bytes < 1024ull * 1024ull)
		{
			return FString::Printf(TEXT("%.1f KB"), double(Bytes) / 1024.0);
		}
		return FString::Printf(TEXT("%.2f MB"), double(Bytes) / (1024.0 * 1024.0));
	}

	static FString FormatPeak(uint32 Peak)
	{
		return (Peak == INDEX_NONE) ? TEXT("-") : FString::Printf(TEXT("%u"), Peak);
	}

	static void SortRows(TArray<FDynamicWindTracksAssetRow>& Rows)
	{
		switch (CVarTracksSortBy.GetValueOnGameThread())
		{
		case 1:
			Rows.Sort([](const FDynamicWindTracksAssetRow& A, const FDynamicWindTracksAssetRow& B)
				{ return A.Committed > B.Committed; });
			break;

		case 2:
			Rows.Sort([](const FDynamicWindTracksAssetRow& A, const FDynamicWindTracksAssetRow& B)
				{ return A.AssetName.LexicalLess(B.AssetName); });
			break;

		case 0:
		default:
			// Unmet first, then committed, so a pool under pressure sorts its worst offenders to the top
			// and ties fall back to the biggest consumer.
			Rows.Sort([](const FDynamicWindTracksAssetRow& A, const FDynamicWindTracksAssetRow& B)
			{
				return (A.Unmet != B.Unmet) ? (A.Unmet > B.Unmet) : (A.Committed > B.Committed);
			});
			break;
		}
	}

	// Frames without a landed readback before the age columns turn red. Readbacks normally land within a few.
	static constexpr uint32 StaleReadbackFrames = 30;

	static FString FormatAge(uint32 AgeFrames)
	{
		return (AgeFrames == INDEX_NONE) ? TEXT("never") : FString::Printf(TEXT("%u"), AgeFrames);
	}

	/** Draws the demand readback queue and the GPU stage counters, in pipeline order. Returns the next Y. */
	static float DrawPipelineCounters(UCanvas* Canvas, const UFont* Font, float Y, const FDynamicWindTracksSnapshot& Local)
	{
		const bool bReadbackStale = Local.OldestDemandReadbackAgeFrames > StaleReadbackFrames;
		DrawLine(Canvas, Font, OriginX, Y, FString::Printf(
			TEXT("Demand readbacks   pending %u   oldest %u frames"),
			Local.DemandReadbacksPending, Local.OldestDemandReadbackAgeFrames),
			bReadbackStale ? BadColor : HeadingColor);
		Y += LineHeight;

		// The snapshot lags the tier CVar by a frame; one built before tier 3 was on carries no shader
		// availability yet, and falls through to "waiting for readback" below.
		if (Local.bPipelineDiagnosticsRequested && !Local.bPipelineShadersAvailable)
		{
			DrawLine(Canvas, Font, OriginX, Y,
				TEXT("Pipeline counters unavailable: debug permutations not compiled (DynamicWind.CompileDebugShaders=0)"),
				WarnColor);
			return Y + LineHeight + 6.0f;
		}

		if (Local.PipelineCounters.Num() != DYNAMIC_WIND_DEBUG_NUM_COUNTERS)
		{
			DrawLine(Canvas, Font, OriginX, Y, TEXT("Pipeline counters   waiting for readback"), NormalColor);
			return Y + LineHeight + 6.0f;
		}

		const bool bCountersStale = Local.PipelineCountersAgeFrames > StaleReadbackFrames;
		DrawLine(Canvas, Font, OriginX, Y, FString::Printf(TEXT("Pipeline counters   %s frames old"),
			*FormatAge(Local.PipelineCountersAgeFrames)), bCountersStale ? BadColor : HeadingColor);
		Y += LineHeight;

		static const TCHAR* const CounterNames[DYNAMIC_WIND_DEBUG_NUM_COUNTERS] =
		{
			TEXT("Chunks survived"),
			TEXT("Candidates"),
			TEXT("Lookup misses (non-wind)"),
			TEXT("Deforming rejected"),
			TEXT("Visible"),
			TEXT("Visible overflow"),
			TEXT("Promotable"),
			TEXT("Hash hits"),
			TEXT("Alloc ok"),
			TEXT("Alloc failed (unmet)"),
			TEXT("Hash insert failed"),
			TEXT("Hash race lost"),
			TEXT("Trim evicted"),
			TEXT("Sweep demoted"),
		};

		const TArray<uint32>& Counters = Local.PipelineCounters;
		auto CounterColor = [&Counters](int32 Index) -> FLinearColor
		{
			const uint32 Value = Counters[Index];
			switch (Index)
			{
			case DYNAMIC_WIND_DEBUG_VISIBLE_OVERFLOW:
			case DYNAMIC_WIND_DEBUG_HASH_INSERT_FAILED:
				return Value > 0u ? BadColor : NormalColor;
			case DYNAMIC_WIND_DEBUG_ALLOC_FAILED:
				return Value > 0u ? WarnColor : NormalColor;
			case DYNAMIC_WIND_DEBUG_PROMOTABLE:
				return (Value == 0u && Counters[DYNAMIC_WIND_DEBUG_VISIBLE] > 0u) ? WarnColor : NormalColor;
			default:
				return NormalColor;
			}
		};

		// Two columns, read top to bottom: cull stages on the left, reconcile and sweep on the right.
		constexpr int32 RowsPerColumn = (DYNAMIC_WIND_DEBUG_NUM_COUNTERS + 1) / 2;
		constexpr float ColumnWidth = 270.0f;
		constexpr float ValueRight = 240.0f;
		for (int32 Index = 0; Index < DYNAMIC_WIND_DEBUG_NUM_COUNTERS; ++Index)
		{
			const float ColumnX = OriginX + float(Index / RowsPerColumn) * ColumnWidth;
			const float RowY = Y + float(Index % RowsPerColumn) * LineHeight;
			const FLinearColor Color = CounterColor(Index);
			DrawLine(Canvas, Font, ColumnX, RowY, CounterNames[Index], Color);
			DrawRightAligned(Canvas, Font, ColumnX + ValueRight, RowY, FString::Printf(TEXT("%u"), Counters[Index]), Color);
		}

		return Y + float(RowsPerColumn) * LineHeight + 6.0f;
	}

	/** Draws the per-asset pool audit for the rows the asset table shows, in the same order. */
	static void DrawPoolAudit(UCanvas* Canvas, const UFont* Font, float Y, const TArray<FDynamicWindTracksAssetRow>& Rows, int32 ShownRows)
	{
		constexpr float ColRequestedRight = 330.0f;
		constexpr float ColAppliedRight = 390.0f;
		constexpr float ColOccupiedRight = 440.0f;
		constexpr float ColLeakedRight = 490.0f;
		constexpr float ColReadbackRight = 560.0f;
		constexpr float ColTrimRight = 620.0f;

		DrawLine(Canvas, Font, OriginX, Y, TEXT("Pool audit"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColRequestedRight, Y, TEXT("Req"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColAppliedRight, Y, TEXT("Applied"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColOccupiedRight, Y, TEXT("Occ"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColLeakedRight, Y, TEXT("Leak"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColReadbackRight, Y, TEXT("RB age"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColTrimRight, Y, TEXT("Trim s"), HeadingColor);
		Y += LineHeight;

		for (int32 RowIndex = 0; RowIndex < ShownRows; ++RowIndex)
		{
			const FDynamicWindTracksAssetRow& Row = Rows[RowIndex];

			// Applied is what the transform region actually resized to; the committed pool follows it, so a
			// request that never lands leaves the pool stuck regardless of demand.
			const bool bRequestPending = Row.RequestedAnimationCount != 0u && Row.RequestedAnimationCount != Row.AppliedAnimationCount;
			const bool bReadbackStale = Row.DemandReadbackAgeFrames == INDEX_NONE || Row.DemandReadbackAgeFrames > StaleReadbackFrames;
			const FLinearColor RowColor = (Row.LeakedBits > 0u || bReadbackStale) ? BadColor
				: (bRequestPending ? WarnColor : NormalColor);

			DrawLine(Canvas, Font, OriginX, Y, FitNameColumn(Font, Row.AssetName), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColRequestedRight, Y,
				Row.RequestedAnimationCount != 0u ? FString::Printf(TEXT("%u"), Row.RequestedAnimationCount) : FString(TEXT("-")), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColAppliedRight, Y,
				FString::Printf(TEXT("%u"), Row.AppliedAnimationCount), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColOccupiedRight, Y, FormatPeak(Row.OccupiedBits), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColLeakedRight, Y,
				FString::Printf(TEXT("%u"), Row.LeakedBits), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColReadbackRight, Y, FormatAge(Row.DemandReadbackAgeFrames), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColTrimRight, Y,
				FString::Printf(TEXT("%.1f"), Row.TimeBelowTrim), RowColor);
			Y += LineHeight;
		}
	}

	static void OnDebugDraw(UCanvas* Canvas, APlayerController* /*Controller*/)
	{
		const int32 Tier = CVarTracks.GetValueOnGameThread();
		if (Tier <= 0 || Canvas == nullptr || GEngine == nullptr)
		{
			return;
		}

		const UFont* Font = GEngine->GetSmallFont();
		if (Font == nullptr)
		{
			return;
		}

		FDynamicWindTracksSnapshot Local;
		{
			FScopeLock Lock(&GSnapshotLock);
			Local = GSnapshot;
		}

		float Y = OriginY;

		if (Local.Capacity == 0)
		{
			DrawLine(Canvas, Font, OriginX, Y, TEXT("DynamicWind Tracks   (no slot pool allocated)"),
				NormalColor);
			return;
		}

		const float Fraction = float(Local.TotalCommitted) / float(Local.Capacity);

		DrawLine(Canvas, Font, OriginX, Y, FString::Printf(
			TEXT("DynamicWind Tracks   %u / %u slots  (%.0f%%)   assets %d   unmet %u"),
			Local.TotalCommitted, Local.Capacity, Fraction * 100.0f, Local.Rows.Num(), Local.TotalUnmet),
			Local.TotalUnmet > 0u ? BadColor : HeadingColor);
		Y += LineHeight;

		DrawBar(Canvas, OriginX, Y + 2.0f, Fraction);
		Y += BarHeight + 6.0f;

		if (Local.BoneStateWatermark > 0u)
		{
			const uint32 CardinalUnits = FMath::Min(Local.BoneStateCardinal, Local.BoneStateUsed);
			const uint32 ChunkUnits = Local.BoneStateUsed - CardinalUnits;
			const uint64 BytesPer = uint64(Local.BoneStateBytesPerElement);

			DrawLine(Canvas, Font, OriginX, Y, FString::Printf(
				TEXT("Bone state   %s used of %s watermark"),
				*FormatBytes(uint64(Local.BoneStateUsed) * BytesPer),
				*FormatBytes(uint64(Local.BoneStateWatermark) * BytesPer)), HeadingColor);
			Y += LineHeight;

			DrawSpanMap(Canvas, OriginX, Y + 2.0f, Local.BoneStateWatermark, Local.BoneStateSpans);
			Y += BarHeight + 4.0f;

			DrawLine(Canvas, Font, OriginX, Y, FString::Printf(TEXT("cardinal %s"),
				*FormatBytes(uint64(CardinalUnits) * BytesPer)), CardinalColor);
			DrawRightAligned(Canvas, Font, OriginX + ColMinRight, Y, FString::Printf(TEXT("chunks %s"),
				*FormatBytes(uint64(ChunkUnits) * BytesPer)), ChunkColor);
			DrawRightAligned(Canvas, Font, OriginX + ColMemoryRight, Y, FString::Printf(TEXT("free %s"),
				*FormatBytes(uint64(Local.BoneStateWatermark - Local.BoneStateUsed) * BytesPer)), NormalColor);
			Y += LineHeight;

			const uint32 FreeUnits = Local.BoneStateWatermark - Local.BoneStateUsed;
			const bool bFragmented = Local.BoneStateFreeRunCount > 1u && FreeUnits > 0u
				&& Local.BoneStateLargestFreeRun < FreeUnits;
			DrawLine(Canvas, Font, OriginX, Y, FString::Printf(
				TEXT("%u allocations   %u free run%s   largest %s"),
				Local.BoneStateSpans.Num(), Local.BoneStateFreeRunCount,
				Local.BoneStateFreeRunCount == 1u ? TEXT("") : TEXT("s"),
				*FormatBytes(uint64(Local.BoneStateLargestFreeRun) * BytesPer)),
				bFragmented ? WarnColor : NormalColor);
			Y += LineHeight + 6.0f;
		}
		else
		{
			Y += 2.0f;
		}

		if (Tier >= 3)
		{
			Y = DrawPipelineCounters(Canvas, Font, Y, Local);
		}

		if (Tier < 2 || Local.Rows.Num() == 0)
		{
			return;
		}

		SortRows(Local.Rows);

		DrawLine(Canvas, Font, OriginX, Y, TEXT("Asset"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColCommittedRight, Y, TEXT("Cmt"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColMinRight, Y, TEXT("Min"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColPeakRight, Y, TEXT("Peak"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColUnmetRight, Y, TEXT("Unmet"), HeadingColor);
		DrawRightAligned(Canvas, Font, OriginX + ColMemoryRight, Y, TEXT("Bone Mem"), HeadingColor);
		Y += LineHeight;

		const int32 MaxRows = FMath::Max(CVarTracksMaxRows.GetValueOnGameThread(), 1);
		const int32 ShownRows = FMath::Min(MaxRows, Local.Rows.Num());

		for (int32 RowIndex = 0; RowIndex < ShownRows; ++RowIndex)
		{
			const FDynamicWindTracksAssetRow& Row = Local.Rows[RowIndex];
			const FLinearColor RowColor = Row.Unmet > 0u ? BadColor : NormalColor;

			DrawLine(Canvas, Font, OriginX, Y, FitNameColumn(Font, Row.AssetName), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColCommittedRight, Y,
				FString::Printf(TEXT("%u"), Row.Committed), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColMinRight, Y,
				FString::Printf(TEXT("%u"), Row.MinCommitted), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColPeakRight, Y, FormatPeak(Row.Peak), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColUnmetRight, Y,
				FString::Printf(TEXT("%u"), Row.Unmet), RowColor);
			DrawRightAligned(Canvas, Font, OriginX + ColMemoryRight, Y,
				FormatBytes(Row.BoneStateBytes), RowColor);
			Y += LineHeight;
		}

		if (ShownRows < Local.Rows.Num())
		{
			uint32 RemainingCommitted = 0;
			uint32 RemainingUnmet = 0;
			uint64 RemainingBytes = 0;
			for (int32 RowIndex = ShownRows; RowIndex < Local.Rows.Num(); ++RowIndex)
			{
				RemainingCommitted += Local.Rows[RowIndex].Committed;
				RemainingUnmet += Local.Rows[RowIndex].Unmet;
				RemainingBytes += Local.Rows[RowIndex].BoneStateBytes;
			}

			DrawLine(Canvas, Font, OriginX, Y,
				FString::Printf(TEXT("... %d more"), Local.Rows.Num() - ShownRows), NormalColor);
			DrawRightAligned(Canvas, Font, OriginX + ColCommittedRight, Y,
				FString::Printf(TEXT("%u"), RemainingCommitted), NormalColor);
			DrawRightAligned(Canvas, Font, OriginX + ColUnmetRight, Y,
				FString::Printf(TEXT("%u"), RemainingUnmet), NormalColor);
			DrawRightAligned(Canvas, Font, OriginX + ColMemoryRight, Y,
				FormatBytes(RemainingBytes), NormalColor);
			Y += LineHeight;
		}

		if (Tier >= 3)
		{
			DrawPoolAudit(Canvas, Font, Y + 6.0f, Local.Rows, ShownRows);
		}
	}

	void Register()
	{
		if (!GDrawHandle.IsValid())
		{
			GDrawHandle = UDebugDrawService::Register(ShowFlagName,
				FDebugDrawDelegate::CreateStatic(&OnDebugDraw));
		}
	}

	void Unregister()
	{
		if (GDrawHandle.IsValid())
		{
			UDebugDrawService::Unregister(GDrawHandle);
			GDrawHandle.Reset();
		}

		FScopeLock Lock(&GSnapshotLock);
		GSnapshot = FDynamicWindTracksSnapshot();
	}

	bool IsEnabled()
	{
		return CVarTracks.GetValueOnAnyThread() > 0;
	}

	bool WantsPipelineDiagnostics()
	{
		return CVarTracks.GetValueOnAnyThread() >= 3;
	}

	void Publish(FDynamicWindTracksSnapshot&& Snapshot)
	{
		FScopeLock Lock(&GSnapshotLock);
		GSnapshot = MoveTemp(Snapshot);
	}
}

#undef LOCTEXT_NAMESPACE

#else // !UE_ENABLE_DEBUG_DRAWING

namespace DynamicWindTracksHUD
{
	void Register() {}
	void Unregister() {}
	bool IsEnabled() { return false; }
	bool WantsPipelineDiagnostics() { return false; }
	void Publish(FDynamicWindTracksSnapshot&&) {}
}

#endif // UE_ENABLE_DEBUG_DRAWING