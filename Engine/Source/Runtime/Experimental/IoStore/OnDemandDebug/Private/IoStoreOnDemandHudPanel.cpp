// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreOnDemandHudPanel.h"

#include "CanvasItem.h"
#include "Containers/ArrayView.h"
#include "Debug/DebugDrawService.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "PersistentCVarSettings.h"

namespace UE::IoStore
{

static bool GIaxShowDebugHud = false;
static FAutoConsoleVariableRef CVar_IaxShowDebugHud(
	TEXT("iax.ShowDebugHud"),
	GIaxShowDebugHud,
	TEXT("Show the IAX debug hud."),
	ECVF_Default);

/**
 * DEPRECATED. The legacy cvar that used to drive the old on-screen statistics. It now enables this same debug hud
 * so existing usage keeps working. Prefer iax.ShowDebugHud. When this cvar is what enabled the hud a red warning
 * line is shown, so the cvar can be retired in a couple of weeks.
 */
static bool GIasDisplayOnScreenStatistics = false;
static FAutoConsoleVariableRef CVar_IasDisplayOnScreenStatistics(
	TEXT("ias.DisplayOnScreenStatistics"),
	GIasDisplayOnScreenStatistics,
	TEXT("DEPRECATED. Prefer iax.ShowDebugHud. Enables the IAX debug hud through the legacy cvar."),
	ECVF_Default);

static int32 GIaxHudPos = 2;
static FAutoConsoleVariableRef CVar_IaxHudPos(
	TEXT("iax.HudPos"),
	GIaxHudPos,
	TEXT("Position of the IAX debug hud. 0=centre, 1=top-left, 2=top-right, 3=bottom-left, 4=bottom-right."),
	ECVF_Default);

static int32 GIaxHudOpacityBackground = 75;
static FAutoConsoleVariableRef CVar_IaxHudOpacityBackground(
	TEXT("iax.HudOpacity.Background"),
	GIaxHudOpacityBackground,
	TEXT("Background opacity of the IAX debug hud, 0-100."),
	ECVF_Default);

static int32 GIaxHudOpacityText = 100;
static FAutoConsoleVariableRef CVar_IaxHudOpacityText(
	TEXT("iax.HudOpacity.Text"),
	GIaxHudOpacityText,
	TEXT("Text opacity of the IAX debug hud, 0-100."),
	ECVF_Default);

static int32 GIaxHudHoverOpacityScale = 25;
static FAutoConsoleVariableRef CVar_IaxHudHoverOpacityScale(
	TEXT("iax.HudOpacity.MouseOver"),
	GIaxHudHoverOpacityScale,
	TEXT("Opacity of the whole IAX debug hud as a percentage while the mouse is over it, so it stops obscuring the UI behind it. 100 = normal opacity, 0 = fully hidden."),
	ECVF_Default);

static bool GIaxHudShowDataRate = true;
static FAutoConsoleVariableRef CVar_IaxHudShowDataRate(
	TEXT("iax.HudShowDataRate"),
	GIaxHudShowDataRate,
	TEXT("Show the data rate graph in the IAX debug hud."),
	ECVF_Default);

static bool GIaxHudShowDataRateCap = true;
static FAutoConsoleVariableRef CVar_IaxHudShowDataRateCap(
	TEXT("iax.HudShowDataRateCap"),
	GIaxHudShowDataRateCap,
	TEXT("Show the data rate cap overlay on the data rate graph."),
	ECVF_Default);

static bool GIaxHudShowDataRateValues = true;
static FAutoConsoleVariableRef CVar_IaxHudShowDataRateValues(
	TEXT("iax.HudShowDataRateValues"),
	GIaxHudShowDataRateValues,
	TEXT("Show the Y-axis scale value labels on the data rate graph."),
	ECVF_Default);

static int32 GIaxHudDataRateSampleCount = 30;
static FAutoConsoleVariableRef CVar_IaxHudDataRateSampleCount(
	TEXT("iax.HudDataRateSampleCount"),
	GIaxHudDataRateSampleCount,
	TEXT("Seconds of history retained in the data rate graph (one sample per second). Older samples are dropped off the back once this is exceeded."),
	ECVF_Default);

static int32 GIaxHudScale = 80;
static FAutoConsoleVariableRef CVar_IaxHudScale(
	TEXT("iax.HudScale"),
	GIaxHudScale,
	TEXT("Scale of the IAX debug hud as a percentage. 100 = normal size, 50 = half size."),
	ECVF_Default);

/**
 * The hud customization cvars persisted across sessions, managed by the panel's FPersistentCVarSettings. The
 * names double as the keys written to its config section. The top-level iax.ShowDebugHud visibility toggle is
 * deliberately absent, so a debug hud left on does not silently reappear next session.
 */
static const TCHAR* const GHudPersistentCVarNames[] =
{
	TEXT("iax.HudPos"),
	TEXT("iax.HudOpacity.Background"),
	TEXT("iax.HudOpacity.Text"),
	TEXT("iax.HudOpacity.MouseOver"),
	TEXT("iax.HudShowDataRate"),
	TEXT("iax.HudShowDataRateCap"),
	TEXT("iax.HudShowDataRateValues"),
	TEXT("iax.HudDataRateSampleCount"),
	TEXT("iax.HudScale"),
};

/** Returns Color with its alpha multiplied by OpacityScale. Used to fade the whole HUD uniformly while the mouse is over it. */
static FLinearColor WithScaledAlpha(FLinearColor Color, float OpacityScale)
{
	Color.A *= OpacityScale;
	return Color;
}

/**
 * Draws an axis-aligned line as a translucent tile.
 * FCanvasLineItem cannot be used for faded lines because FBatchedElements::AddLine forces the color's
 * alpha to 1 ("legacy code relies on Color.A being ignored"). Tiles honor alpha, so HUD lines drawn this
 * way fade with the rest of the HUD on hover.
 */
static void DrawTranslucentLine(UCanvas* Canvas, FVector2D Start, FVector2D End, float Thickness, const FLinearColor& Color)
{
	const FVector2D Min(FMath::Min(Start.X, End.X), FMath::Min(Start.Y, End.Y));
	const FVector2D Size(
		FMath::Max(FMath::Abs(End.X - Start.X), Thickness),
		FMath::Max(FMath::Abs(End.Y - Start.Y), Thickness));

	FCanvasTileItem Line(Min, Size, Color);
	Line.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Line);
}

/** Draws a rectangle outline using four translucent line tiles (see DrawTranslucentLine). */
static void DrawTranslucentBox(UCanvas* Canvas, FVector2D Min, FVector2D Size, float Thickness, const FLinearColor& Color)
{
	const FVector2D Max = Min + Size;
	DrawTranslucentLine(Canvas, FVector2D(Min.X, Min.Y), FVector2D(Max.X, Min.Y), Thickness, Color);
	DrawTranslucentLine(Canvas, FVector2D(Min.X, Max.Y), FVector2D(Max.X, Max.Y), Thickness, Color);
	DrawTranslucentLine(Canvas, FVector2D(Min.X, Min.Y), FVector2D(Min.X, Max.Y), Thickness, Color);
	DrawTranslucentLine(Canvas, FVector2D(Max.X, Min.Y), FVector2D(Max.X, Max.Y), Thickness, Color);
}

static constexpr int32 NumHorizontalGridLines = 3;

struct FGraphData
{
	/** Stabilized throughput samples, newest first. Index 0 is drawn at the rightmost slot. */
	TConstArrayView<uint32> Samples;

	/** Rate limit cap for each entry in Samples, kept in lockstep. A non-positive value means uncapped. */
	TConstArrayView<int32> RateLimitSamples;

	/**
	 * Number of slots the plot is laid out for, independent of how many samples are present. Samples.Num() may be
	 * fewer while the history fills, so the slot geometry stays fixed and the plot fills in from the right edge.
	 */
	int32 MaxSamples = 0;

	uint32 PeakValue = 0;
	float BackgroundAlpha = 0.0f;

	/** Multiplied into every color's alpha so the whole graph fades with the rest of the HUD on hover. */
	float OpacityScale = 1.0f;
};

/**
 * Returns the whole-pixel X of the slot boundary at SlotFromLeft (0 = the plot's left edge, NumSlots = its right edge).
 * Snapping every boundary to a pixel keeps the gaps between bars uniform: the sub-pixel remainder of the slot width is
 * spread evenly across the slots instead of accumulating into ragged 1-2px gaps as the count changes.
 */
static double SnapSlotEdgeX(double GraphLeft, double GraphWidth, int32 NumSlots, int32 SlotFromLeft)
{
	return FMath::RoundToDouble(GraphLeft + double(SlotFromLeft) * GraphWidth / double(NumSlots));
}

/** Renders an evenly-spaced bar chart, one bar per sample. Bars sit in fixed slots so each value reads as a discrete time block. Slot boundaries snap to whole pixels (see SnapSlotEdgeX) so the gaps stay uniform at any sample count. */
static void DrawGraphBars(
	UCanvas* Canvas,
	FVector2D Origin,
	FVector2D Size,
	const FGraphData& GraphData)
{
	const int32 NumSamples = GraphData.Samples.Num();
	const int32 NumSlots = FMath::Max(GraphData.MaxSamples, 1);
	const float MaxSample = float(FMath::Max(GraphData.PeakValue, 1u));

	const double BarSlotWidth = Size.X / NumSlots;
	const double BarFillRatio = 0.85;

	// One fixed pixel gap for every bar, so the spacing reads as uniform. With the slot boundaries snapped to whole
	// pixels the bar widths then vary by at most one pixel as the slots absorb the sub-pixel remainder.
	const double BarGap = FMath::Max(1.0, FMath::RoundToDouble(BarSlotWidth * (1.0 - BarFillRatio)));
	const double LeftInset = FMath::FloorToDouble(BarGap * 0.5);
	const double RightInset = BarGap - LeftInset;
	const double Bottom = Origin.Y + Size.Y;

	const FLinearColor BarColor = WithScaledAlpha(FLinearColor(0.5f, 1.0f, 1.0f, 0.85f), GraphData.OpacityScale);

	for (int32 SampleIndex = 0; SampleIndex < NumSamples; SampleIndex++)
	{
		// Sample[0] is the newest, drawn at the rightmost slot. The history fills in from the right as it grows.
		const int32 SlotFromLeft = NumSlots - 1 - SampleIndex;
		const double SlotLeft = SnapSlotEdgeX(Origin.X, Size.X, NumSlots, SlotFromLeft);
		const double SlotRight = SnapSlotEdgeX(Origin.X, Size.X, NumSlots, SlotFromLeft + 1);

		const double BarLeft = SlotLeft + LeftInset;
		const double BarWidth = FMath::Max(1.0, (SlotRight - RightInset) - BarLeft);
		const double BarHeight = Size.Y * double(GraphData.Samples[SampleIndex]) / MaxSample;
		const double BarTop = Bottom - BarHeight;

		FCanvasTileItem Bar(
			FVector2D(BarLeft, BarTop),
			FVector2D(BarWidth, BarHeight),
			BarColor);
		Bar.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Bar);
	}
}

/**
 * Renders the HTTP rate limit as a red step line across the graph. The line is drawn across every populated history
 * slot regardless of the throughput sample value, so the cap stays visible even while throughput is zero. Slots with
 * a non-positive cap are uncapped and produce no line; caps larger than PeakValue are clamped to the top of the graph.
 */
static void DrawRateLimitLine(
	UCanvas* Canvas,
	FVector2D Origin,
	FVector2D Size,
	const FGraphData& GraphData)
{
	const int32 NumSamples = GraphData.Samples.Num();
	const int32 NumSlots = FMath::Max(GraphData.MaxSamples, 1);
	const float MaxSample = float(FMath::Max(GraphData.PeakValue, 1u));

	const FLinearColor LineColor = WithScaledAlpha(FLinearColor(1.0f, 0.2f, 0.2f, 0.9f), GraphData.OpacityScale);

	if (NumSamples == 0)
	{
		return;
	}

	// Draw across the whole populated history, independent of the throughput values, so the cap renders even where the sample is zero.
	const int32 MinDataSampleIndex = 0;
	const int32 MaxDataSampleIndex = NumSamples - 1;

	auto YForCap = [&](int32 Cap) -> double
	{
		if (float(Cap) > MaxSample)
		{
			return Origin.Y;
		}
		return Origin.Y + Size.Y * (1.0 - double(Cap) / MaxSample);
	};

	for (int32 SampleIndex = MinDataSampleIndex; SampleIndex <= MaxDataSampleIndex; SampleIndex++)
	{
		const int32 Cap = GraphData.RateLimitSamples[SampleIndex];
		if (Cap <= 0)
		{
			continue;
		}

		// Sample[0] is the newest, drawn at the rightmost slot. Slot edges snap to whole pixels to match the bars.
		const int32 SlotFromLeft = NumSlots - 1 - SampleIndex;
		const double SlotLeft = SnapSlotEdgeX(Origin.X, Size.X, NumSlots, SlotFromLeft);
		const double SlotRight = SnapSlotEdgeX(Origin.X, Size.X, NumSlots, SlotFromLeft + 1);
		const double SegmentY = YForCap(Cap);

		DrawTranslucentLine(Canvas, FVector2D(SlotLeft, SegmentY), FVector2D(SlotRight, SegmentY), 1.0f, LineColor);

		// Vertical connector to the previous (newer, to the right) slot when both are capped and the level changes.
		if (SampleIndex > MinDataSampleIndex)
		{
			const int32 PreviousCap = GraphData.RateLimitSamples[SampleIndex - 1];
			if (PreviousCap > 0)
			{
				const double PreviousY = YForCap(PreviousCap);
				if (!FMath::IsNearlyEqual(SegmentY, PreviousY))
				{
					DrawTranslucentLine(Canvas, FVector2D(SlotRight, SegmentY), FVector2D(SlotRight, PreviousY), 1.0f, LineColor);
				}
			}
		}
	}
}

/** Rounds Value up to a power-of-two-derived "nice" maximum suitable for a Y-axis scale. Each octave is sub-divided into 1.0, 1.25, 1.5, 2.0 of the next-lower power of two, e.g. 4142 -> 5120 (1.25 * 4096). */
static uint32 RoundUpToNiceScale(uint32 Value)
{
	if (Value <= 1)
	{
		return Value;
	}

	const uint32 Magnitude = uint32(1) << FMath::FloorLog2(Value);
	const uint32 Candidates[] = {
		Magnitude,
		Magnitude + (Magnitude >> 2),
		Magnitude + (Magnitude >> 1),
		Magnitude << 1,
	};

	for (uint32 Candidate : Candidates)
	{
		if (Candidate >= Value)
		{
			return Candidate;
		}
	}

	return Magnitude << 1;
}

/** Renders Y-axis scale labels next to the graph's horizontal lines (top edge, the grid lines, bottom edge). Labels are right-aligned to LabelRightX so digit counts line up. PeakValue labels the top line; 0 labels the bottom. */
static void DrawGraphScaleLabels(
	UCanvas* Canvas,
	const UFont* Font,
	float ScaleFactor,
	double GraphTopY,
	double GraphBottomY,
	double LabelRightX,
	uint32 PeakValue,
	float OpacityScale)
{
	const int32 NumLabels = NumHorizontalGridLines + 2;
	const float LineHeight = Font->GetMaxCharHeight() * ScaleFactor;
	const double GraphSpanY = GraphBottomY - GraphTopY;
	const FLinearColor LabelColor = WithScaledAlpha(FLinearColor(0.65f, 0.65f, 0.65f, 1.0f), OpacityScale);

	for (int32 ScaleIndex = 0; ScaleIndex < NumLabels; ScaleIndex++)
	{
		const bool bIsBottomLabel = (ScaleIndex == NumLabels - 1);

		// No data yet: every line would print "0", so only the bottom label is drawn for context.
		if (PeakValue == 0 && !bIsBottomLabel)
		{
			continue;
		}

		const uint32 ScaleValue = uint32(uint64(PeakValue) * uint64(NumLabels - 1 - ScaleIndex) / uint64(NumLabels - 1));
		const double LineY = GraphTopY + GraphSpanY * double(ScaleIndex) / double(NumLabels - 1);

		// Bottom label is nudged up to match the graph's left-edge padding so its glyphs don't crowd the bottom border.
		const double BottomEdgePadding = bIsBottomLabel ? 5.0 * ScaleFactor : 0.0;
		const double TextY = LineY - LineHeight * 0.5 - BottomEdgePadding;

		const FString ScaleText = FString::Printf(TEXT("%u"), ScaleValue);
		float TextWidth = 0.0f, TextHeight = 0.0f;
		Canvas->TextSize(Font, ScaleText, TextWidth, TextHeight);

		FCanvasTextItem ScaleLabel(
			FVector2D(LabelRightX - TextWidth * ScaleFactor, TextY),
			FText::FromString(ScaleText),
			Font,
			LabelColor);
		ScaleLabel.EnableShadow(WithScaledAlpha(FLinearColor::Black, OpacityScale));
		ScaleLabel.Scale = FVector2D(ScaleFactor, ScaleFactor);
		Canvas->DrawItem(ScaleLabel);
	}
}

/** Renders the shared graph chrome (background, border, horizontal grid), the bar chart, then the rate limit overlay. */
static void DrawGraph(
	UCanvas* Canvas,
	FVector2D Origin,
	FVector2D Size,
	const FGraphData& GraphData)
{
	const FLinearColor GridColor = WithScaledAlpha(FLinearColor(0.25f, 0.25f, 0.25f, 0.4f), GraphData.OpacityScale);
	const double RightEdge = Origin.X + Size.X;

	// Darker background rect to frame the plot area
	{
		FCanvasTileItem GraphBg(Origin, FVector2D(Size.X, Size.Y), FLinearColor(0.03f, 0.05f, 0.05f, GraphData.BackgroundAlpha));
		GraphBg.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(GraphBg);
	}

	// 1px border around the plot area in the grid color
	DrawTranslucentBox(Canvas, Origin, FVector2D(Size.X, Size.Y), 1.0f, GridColor);

	// Horizontal grid: evenly-spaced lines dividing the graph into equal vertical bands.
	for (int32 GridIndex = 1; GridIndex <= NumHorizontalGridLines; GridIndex++)
	{
		const double GridY = Origin.Y + Size.Y * (GridIndex / double(NumHorizontalGridLines + 1));
		DrawTranslucentLine(Canvas, FVector2D(Origin.X, GridY), FVector2D(RightEdge, GridY), 1.0f, GridColor);
	}

	DrawGraphBars(Canvas, Origin, Size, GraphData);

	if (GIaxHudShowDataRateCap)
	{
		DrawRateLimitLine(Canvas, Origin, Size, GraphData);
	}
}

/** Assembles the FGraphData handed to DrawGraph from the retained history views and this frame's derived values. */
static FGraphData BuildDataRateGraphData(
	TConstArrayView<uint32> Samples,
	TConstArrayView<int32> RateLimitSamples,
	int32 MaxSamples,
	uint32 PeakValue,
	float BackgroundAlpha,
	float OpacityScale)
{
	FGraphData GraphData;
	GraphData.Samples = Samples;
	GraphData.RateLimitSamples = RateLimitSamples;
	GraphData.MaxSamples = MaxSamples;
	GraphData.PeakValue = PeakValue;
	GraphData.BackgroundAlpha = BackgroundAlpha;
	GraphData.OpacityScale = OpacityScale;
	return GraphData;
}

/** Resolves the top-left corner of the HUD box from the anchor position (iax.HudPos) and the view and box dimensions. */
static FVector2D ResolveHudBoxPosition(int32 AnchorPos, float ViewWidth, float ViewHeight, float BoxWidth, float BoxHeight, float Margin)
{
	switch (AnchorPos)
	{
		case 0: // centre
			return FVector2D((ViewWidth - BoxWidth) * 0.5f, (ViewHeight - BoxHeight) * 0.5f);
		case 2: // top-right
			return FVector2D(ViewWidth - BoxWidth - Margin, Margin);
		case 3: // bottom-left
			return FVector2D(Margin, ViewHeight - BoxHeight - Margin);
		case 4: // bottom-right
			return FVector2D(ViewWidth - BoxWidth - Margin, ViewHeight - BoxHeight - Margin);
		default: // 1 = top-left
			return FVector2D(Margin, Margin);
	}
}

/**
 * Returns the opacity multiplier applied to the whole HUD this frame. While the cursor is over the box the HUD fades
 * to iax.HudHoverOpacityScale so it stops obscuring the UI behind it; otherwise it returns 1 (no fade).
 */
static float ComputeHudHoverScale(float BoxX, float BoxY, float BoxWidth, float BoxHeight)
{
	bool bMouseOverHud = false;
	if (GEngine != nullptr && GEngine->GameViewport != nullptr)
	{
		FVector2D MousePosition;
		if (GEngine->GameViewport->GetMousePosition(MousePosition))
		{
			bMouseOverHud =
				MousePosition.X >= BoxX && MousePosition.X <= BoxX + BoxWidth &&
				MousePosition.Y >= BoxY && MousePosition.Y <= BoxY + BoxHeight;
		}
	}

	return bMouseOverHud
		? float(FMath::Clamp(GIaxHudHoverOpacityScale, 0, 100)) / 100.0f
		: 1.0f;
}

/** Draws the gathered IAX stat lines top-to-bottom from TopLeft. Error lines are red, all others white; every line fades by OpacityScale. */
static void DrawStatLines(
	UCanvas* Canvas,
	const UFont* Font,
	TConstArrayView<FIaxStatLine> Lines,
	FVector2D TopLeft,
	float ScaleFactor,
	float LineHeight,
	float LineSpacing,
	float OpacityScale)
{
	float DrawY = float(TopLeft.Y);
	for (const FIaxStatLine& Line : Lines)
	{
		const FLinearColor Color = WithScaledAlpha(
			Line.Type == EIaxStatLineType::Error ? FLinearColor::Red : FLinearColor::White, OpacityScale);
		FCanvasTextItem TextItem(
			FVector2D(TopLeft.X, DrawY),
			FText::FromString(Line.Text),
			Font,
			Color);
		TextItem.EnableShadow(WithScaledAlpha(FLinearColor::Black, OpacityScale));
		TextItem.Scale = FVector2D(ScaleFactor, ScaleFactor);
		Canvas->DrawItem(TextItem);
		DrawY += LineHeight + LineSpacing;
	}
}

FIoStoreOnDemandHudPanel::FIoStoreOnDemandHudPanel()
{
	LastThroughputPollTime = FPlatformTime::Seconds();

	HudSettings = MakeUnique<FPersistentCVarSettings>(
		TEXT("IoStoreOnDemand.DebugHud"),
		GHudPersistentCVarNames,
		TEXT("iax.HudResetSettings"),
		TEXT("Clear the saved IAX debug hud settings and restore the built-in defaults."));

	// Render through the debug draw service. The service invokes the callback during the viewport
	// draw, when the viewport debug canvas is valid, so there is no viewport binding to miss and no
	// transient canvas to query at the wrong time.
	//
	// The callback only fires for views whose show flag is set. The game build uses the "Game" flag,
	// which is always accessible and set on game and PIE views. The editor build uses "Editor" so the
	// HUD still draws in editor viewports.
#if WITH_EDITOR
	const TCHAR* ShowFlagName = TEXT("Editor");
#else
	const TCHAR* ShowFlagName = TEXT("Game");
#endif // WITH_EDITOR

	DebugDrawDelegateHandle = UDebugDrawService::Register(
		ShowFlagName, FDebugDrawDelegate::CreateRaw(this, &FIoStoreOnDemandHudPanel::OnDebugDraw));
}

FIoStoreOnDemandHudPanel::~FIoStoreOnDemandHudPanel()
{
	UDebugDrawService::Unregister(DebugDrawDelegateHandle);
}

void FIoStoreOnDemandHudPanel::OnDebugDraw(UCanvas* Canvas, APlayerController*)
{
	OnDraw(Canvas);
}

FIoStoreOnDemandHudPanel::FThroughputReadout FIoStoreOnDemandHudPanel::UpdateThroughputHistory(double Now)
{
	FOnDemandHttpStats HttpStats;
	if (const IOnDemandIoStore* Store = TryGetOnDemandIoStore())
	{
		Store->GetHttpStats(HttpStats);
	}

	uint32 ThroughputSamples[FOnDemandHttpStats::SAMPLE_COUNT] = {};
	HttpStats.GetRecvKiBps(ThroughputSamples);

	const int32 MaxSamples = FMath::Max(GIaxHudDataRateSampleCount, 1);

	// Push one stabilized sample per second on a wall-clock timer, matching the API's one-second sample buckets.
	// We deliberately do not react to the API snapshot changing: that snapshot is refreshed by the HTTP event
	// loop on its own I/O-driven schedule, so pushing on change made the graph stall then jump several
	// samples at once. A steady one-second cadence keeps the bars advancing at a uniform rate and keeps the
	// graph animating when downloads have stopped. The history grows up to MaxSamples; once full the oldest
	// sample is dropped off the back, like a ring buffer.
	const double SampleIntervalSeconds = 1.0;
	if ((Now - LastThroughputPollTime) >= SampleIntervalSeconds)
	{
		// Advance by exactly one interval to hold a stable phase. If we have fallen more than one interval
		// behind (the first frame, or after a hitch), resync to now rather than pushing a catch-up burst.
		LastThroughputPollTime += SampleIntervalSeconds;
		if ((Now - LastThroughputPollTime) >= SampleIntervalSeconds)
		{
			LastThroughputPollTime = Now;
		}

		// ThroughputSamples[1] is the sample that has settled out of the newest slot, so it is stable. The rate
		// limit cap in effect now is recorded alongside it, one cap per throughput sample.
		ThroughputHistory.Insert(ThroughputSamples[1], 0);
		RateLimitHistory.Insert(HttpStats.GetRateLimitKiBPerSecond(), 0);
	}

	// Enforce the history cap. Trimming on read also handles iax.HudDataRateSampleCount shrinking at runtime.
	if (ThroughputHistory.Num() > MaxSamples)
	{
		ThroughputHistory.SetNum(MaxSamples);
		RateLimitHistory.SetNum(MaxSamples);
	}

	// Peak across the retained history. Recomputed every frame so the scale shrinks once an older high rolls off.
	uint32 PeakThroughputKiBps = 0;
	for (uint32 Sample : ThroughputHistory)
	{
		PeakThroughputKiBps = FMath::Max(PeakThroughputKiBps, Sample);
	}

	FThroughputReadout Readout;
	Readout.CurrentThroughputKiBps = ThroughputSamples[0];
	Readout.CurrentCapKiBps = HttpStats.GetRateLimitKiBPerSecond();

	// Round the peak up to a nicer scale so the Y-axis labels read as round numbers.
	Readout.NicePeak = RoundUpToNiceScale(PeakThroughputKiBps);
	Readout.MaxSamples = MaxSamples;
	return Readout;
}

void FIoStoreOnDemandHudPanel::OnDraw(UCanvas* Canvas)
{
	const bool bShowFromLegacyCVar = GIasDisplayOnScreenStatistics;
	if (!GIaxShowDebugHud && !bShowFromLegacyCVar)
	{
		return;
	}

	IOnDemandIoStore* IoStore = TryGetOnDemandIoStore();
	TArray<FIaxStatLine> Lines;
	if (IoStore == nullptr || !IoStore->GatherOnScreenStatLines(Lines))
	{
		return;
	}

	// The legacy ias.DisplayOnScreenStatistics cvar now drives this same hud. Warn so the cvar can be retired.
	if (bShowFromLegacyCVar)
	{
		Lines.Insert(FIaxStatLine{ TEXT("ias.DisplayOnScreenStatistics is deprecated. Use iax.ShowDebugHud instead."), EIaxStatLineType::Error }, 0);
	}

	const float ScaleFactor = float(FMath::Max(GIaxHudScale, 1)) / 100.0f;

	const UFont* Font = GEngine->GetSmallFont();
	const float LineHeight = Font->GetMaxCharHeight() * ScaleFactor;
	const float LineSpacing = 1.0f * ScaleFactor;
	const float Padding = 6.0f * ScaleFactor;
	const float GraphGap = 6.0f * ScaleFactor;
	const float LabelHeight = LineHeight;
	const float LabelGap = 4.0f * ScaleFactor;
	const float GraphHeight = 120.0f * ScaleFactor;
	const float Margin = 30.0f;

	// Canvas->TextSize returns natural (unscaled) dimensions; text renders at ScaleFactor size via TextItem.Scale.
	float MaxTextWidth = 0.0f;
	for (const FIaxStatLine& Line : Lines)
	{
		float TextWidth = 0.0f, TextHeight = 0.0f;
		Canvas->TextSize(Font, Line.Text, TextWidth, TextHeight);
		MaxTextWidth = FMath::Max(MaxTextWidth, TextWidth * ScaleFactor);
	}

	const float TotalTextHeight = float(Lines.Num()) * LineHeight + float(FMath::Max(Lines.Num() - 1, 0)) * LineSpacing;
	const float BoxWidth = MaxTextWidth + Padding * 2.0f;
	const float BoxHeight = GIaxHudShowDataRate
		? Padding + TotalTextHeight + GraphGap + LabelHeight + LabelGap + GraphHeight + Padding
		: Padding + TotalTextHeight + Padding;

	const float ViewW = float(Canvas->SizeX);
	const float ViewH = float(Canvas->SizeY);
	const FVector2D BoxPosition = ResolveHudBoxPosition(GIaxHudPos, ViewW, ViewH, BoxWidth, BoxHeight, Margin);
	const float BoxX = float(BoxPosition.X);
	const float BoxY = float(BoxPosition.Y);

	// Fade the whole HUD out while the cursor is over it, so it stops obscuring the UI behind it.
	// HoverScale multiplies every element's alpha (background, border, text, graph) below.
	const float HoverScale = ComputeHudHoverScale(BoxX, BoxY, BoxWidth, BoxHeight);

	const float DefaultPanelAlpha = 0.82f;
	const float DefaultGraphBackgroundAlpha = 0.9f;
	const float PanelAlpha = float(FMath::Clamp(GIaxHudOpacityBackground, 0, 100)) / 100.0f;

	// Text opacity is independent of the background opacity, but still fades with the rest of the HUD on hover.
	const float TextScale = HoverScale * float(FMath::Clamp(GIaxHudOpacityText, 0, 100)) / 100.0f;

	// Semi-transparent background enclosing text + label + graph
	FCanvasTileItem Background(
		FVector2D(BoxX, BoxY),
		FVector2D(BoxWidth, BoxHeight),
		WithScaledAlpha(FLinearColor(0.08f, 0.08f, 0.08f, PanelAlpha), HoverScale));
	Background.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Background);

	// 1px black border
	DrawTranslucentBox(Canvas, FVector2D(BoxX, BoxY), FVector2D(BoxWidth, BoxHeight), 1.0f, WithScaledAlpha(FLinearColor::Black, HoverScale));

	// Draw text lines
	DrawStatLines(Canvas, Font, Lines, FVector2D(BoxX + Padding, BoxY + Padding), ScaleFactor, LineHeight, LineSpacing, TextScale);

	if (GIaxHudShowDataRate)
	{
		const FThroughputReadout Readout = UpdateThroughputHistory(FPlatformTime::Seconds());

		// Reserve room next to the plot for the Y-axis scale labels at each horizontal line.
		// Width is sized from NicePeak since it produces the widest label text.
		float ScaleLabelReserveWidth = 0.0f;
		float ScaleLabelGap = 0.0f;
		if (GIaxHudShowDataRateValues)
		{
			float TextWidth = 0.0f, TextHeight = 0.0f;
			Canvas->TextSize(Font, FString::Printf(TEXT("%u"), Readout.NicePeak), TextWidth, TextHeight);
			ScaleLabelReserveWidth = TextWidth * ScaleFactor;
			ScaleLabelGap = 4.0f * ScaleFactor;
		}

		// Labels sit on the side of the graph closest to the screen edge that the HUD is anchored to (left positions 1 and 3); otherwise they sit on the right.
		const bool bLabelsOnLeft = (GIaxHudPos == 1 || GIaxHudPos == 3);
		const float GraphOriginX = bLabelsOnLeft
			? BoxX + Padding + ScaleLabelReserveWidth + ScaleLabelGap
			: BoxX + Padding;

		const float LabelY = BoxY + Padding + TotalTextHeight + GraphGap;
		const FVector2D GraphOrigin(GraphOriginX, LabelY + LabelHeight + LabelGap);
		const FVector2D GraphSize(BoxWidth - Padding * 2.0f - ScaleLabelGap - ScaleLabelReserveWidth, GraphHeight);

		const FString CapText = Readout.CurrentCapKiBps > 0
			? FString::Printf(TEXT("%d"), Readout.CurrentCapKiBps)
			: FString(TEXT("∞"));

		FCanvasTextItem GraphLabel(
			FVector2D(BoxX + Padding, LabelY),
			FText::FromString(FString::Printf(TEXT("Data Throughput: %u / %s KiB/s"), Readout.CurrentThroughputKiBps, *CapText)),
			Font,
			WithScaledAlpha(FLinearColor(0.65f, 0.65f, 0.65f, 1.0f), TextScale));

		GraphLabel.EnableShadow(WithScaledAlpha(FLinearColor::Black, TextScale));
		GraphLabel.Scale = FVector2D(ScaleFactor, ScaleFactor);
		Canvas->DrawItem(GraphLabel);

		const float GraphBackgroundAlpha = FMath::Clamp(PanelAlpha * (DefaultGraphBackgroundAlpha / DefaultPanelAlpha), 0.0f, 1.0f) * HoverScale;
		const FGraphData GraphData = BuildDataRateGraphData(
			ThroughputHistory, RateLimitHistory, Readout.MaxSamples, Readout.NicePeak, GraphBackgroundAlpha, HoverScale);
		DrawGraph(Canvas, GraphOrigin, GraphSize, GraphData);

		if (GIaxHudShowDataRateValues)
		{
			const double ScaleLabelRightX = bLabelsOnLeft
				? double(BoxX + Padding + ScaleLabelReserveWidth)
				: GraphOrigin.X + GraphSize.X + ScaleLabelGap + ScaleLabelReserveWidth;
			DrawGraphScaleLabels(Canvas, Font, ScaleFactor, GraphOrigin.Y, GraphOrigin.Y + GraphSize.Y, ScaleLabelRightX, Readout.NicePeak, TextScale);
		}
	}
}

} // namespace UE::IoStore
