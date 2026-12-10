// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerTimeSliderController.h"
#include "MVVM/ViewModels/OutlinerSpacer.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/SharedViewModelData.h"
#include "MVVM/Views/SOutlinerView.h"
#include "MVVM/Extensions/IClockExtension.h"
#include "TrackEditors/TimeWarpTrackEditor.h"
#include "Channels/MovieSceneTimeWarpChannel.h"
#include "SequencerTimeDomainOverride.h"
#include "SequencerToolMenuContext.h"
#include "SSequencer.h"
#include "Fonts/SlateFontInfo.h"
#include "Rendering/DrawElements.h"
#include "Misc/Paths.h"
#include "Layout/WidgetPath.h"
#include "Framework/Application/MenuStack.h"
#include "Misc/InputState.h"
#include "Fonts/FontMeasure.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Textures/SlateIcon.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Styling/AppStyle.h"
#include "SequencerCommands.h"
#include "SequencerCommonHelpers.h"
#include "SequencerMarkedFrameHelper.h"
#include "SequencerSettings.h"
#include "Misc/KeyHelperUtils.h"
#include "Misc/QualifiedFrameTime.h"
#include "MovieSceneTimeHelpers.h"
#include "CommonFrameRates.h"
#include "ScopedMarkedFrameLayout.h"
#include "ScopedTransaction.h"
#include "Sequencer.h"
#include "SequencerUtilities.h"
#include "Decorations/MovieSceneScalingAnchors.h"
#include "Menus/SequencerMarkedFrameContextMenu.h"
#include "MovieSceneSequence.h"
#include "MovieScene.h"
#include "Compilation/MovieSceneCompiledDataManager.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "SequencerSelectedKey.h"
#include "Templates/UnrealTemplate.h"
#include "Widgets/SMarkedFrameEdit.h"

#define LOCTEXT_NAMESPACE "TimeSlider"

namespace ScrubConstants
{
	/** The minimum amount of pixels between each major ticks on the widget */
	static constexpr int32 MinPixelsPerDisplayTick = 12;

	/**The smallest number of units between between major tick marks */
	static constexpr float MinDisplayTickSpacing = .001f;

	/**The fraction of the current view range to scroll per unit delta  */
	static constexpr float ScrollPanFraction = .1f;

	/** Marked frame label box margin */
	static constexpr int32 MarkLabelBoxMargin = 2;

	/** Marked frame label box margin on the opposite side of the marker time */
	static constexpr int32 MarkLabelBoxWideMargin = 4;

	/** Height for each marked frame range row in layer display mode */
	static constexpr float MarkedFrameLayerHeight = 18.f;

	static constexpr float BrushSizeInSlateUnits = 3.f;
	static constexpr float DragToleranceSlateUnits = 2.f;
	static constexpr float MouseTolerance = 2.f;

	/** Fill opacity for a mark range band, hovered/selected vs idle */
	static constexpr float MarkedFrameRangeHoveredFillOpacity = .18f;
	static constexpr float MarkedFrameRangeFillOpacity = .1f;

	/** Accent line thickness for a mark: hovered, emphasized (mark selection / mark range edge), or idle */
	static constexpr float MarkedFrameHoveredLineThickness = 3.f;
	static constexpr float MarkedFrameEmphasizedLineThickness = 2.f;
	static constexpr float MarkedFrameLineThickness = 1.f;

	/** Fallback major tick height when the sequence has no clock extension to supply one */
	static constexpr float DefaultMajorTickHeight = 9.f;

	/** Gap the frame number labels leave above the tick marks */
	static constexpr float MajorTickLabelInset = 3.f;
}

bool GSequencerShowTimeWarpScrubberLink = false;
FAutoConsoleVariableRef CVarSequencerShowTimeWarpScrubberLink(
	TEXT("Sequencer.ShowTimeWarpScrubberLink"),
	GSequencerShowTimeWarpScrubberLink,
	TEXT("(Default: false) When enabled, shows a dashed link to link warped and unwarped time scrubbers."),
	ECVF_Default
);


FSequencerTimeSliderController::FSequencerTimeSliderController( const FTimeSliderArgs& InArgs, TWeakPtr<FSequencer> InWeakSequencer )
	: WeakSequencer(InWeakSequencer)
	, TimeSliderArgs(InArgs)
{
	ScrubFillBrush                 = FAppStyle::GetBrush(TEXT("Sequencer.Timeline.ScrubFill"));
	FrameBlockScrubHandleDownBrush = FAppStyle::GetBrush(TEXT("Sequencer.Timeline.FrameBlockScrubHandle"));
	VanillaScrubHandleDownBrush    = FAppStyle::GetBrush(TEXT("Sequencer.Timeline.ScrubHandle"));

	FontMeasureService = FSlateApplication::Get().GetRenderer()->GetFontMeasureService().ToSharedPtr();
	SmallLayoutFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);
	SmallBoldLayoutFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);

	if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
	{
		Sequencer->OnGlobalTimeChanged().AddRaw(this, &FSequencerTimeSliderController::SetIsEvaluating);
	}

	// Bound once, every inline and flushed mark-drag apply routes through here
	MarkDragCoalescer.SetApplyFunction([this](const FFrameNumber& InDiffFrames)
		{
			ApplyMarkDragDiff(InDiffFrames);
		});
}

FSequencerTimeSliderController::~FSequencerTimeSliderController()
{
	if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
	{
		Sequencer->OnGlobalTimeChanged().RemoveAll(this);
	}
}

FFrameTime FSequencerTimeSliderController::SnapSequencerTime(FFrameTime InTime) const
{
	using namespace UE::Sequencer;
	
	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return InTime;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return InTime;
	}

	if (SequencerSettings->GetForceWholeFrames())
	{
		if (Sequencer->GetScrubStyle() == ESequencerScrubberStyle::FrameBlock)
		{
			// Floor to the display frame
			InTime = ConvertFrameTime(ConvertFrameTime(InTime, GetTickResolution(), GetDisplayRate()).FloorToFrame(), GetDisplayRate(), GetTickResolution());
		}
		else
		{
			// Snap (round) to display rate
			InTime = FFrameRate::Snap(InTime, GetTickResolution(), GetDisplayRate());
		}
	}
	if (SequencerSettings->GetIsSnapEnabled())
	{
		TViewModelPtr<IClockExtension> Clock = Sequencer->GetViewModel()->GetRootSequenceModel().ImplicitCast();
		if (Clock.IsValid() && Clock->SupportsSnapping() && Clock->ShouldSnapFrameTime())
		{
			InTime = Clock->SnapFrameTime(InTime);
		}
	}

	return InTime;
}

FFrameTime FSequencerTimeSliderController::ComputeScrubTimeFromMouse(const FGeometry& Geometry, const FPointerEvent& MouseEvent, FScrubRangeToScreen RangeToScreen) const
{
	FVector2D           ScreenSpacePosition = MouseEvent.GetScreenSpacePosition();
	FVector2D           CursorPos     = Geometry.AbsoluteToLocal( ScreenSpacePosition );
	double              MouseSeconds  = RangeToScreen.LocalXToInput( CursorPos.X );
	FFrameTime          ScrubTime     = MouseSeconds * GetTickResolution();

	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return ScrubTime;
	}
	
	ScrubTime = SnapSequencerTime(ScrubTime);

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if ((SequencerSettings && SequencerSettings->GetIsSnapEnabled()) || MouseEvent.IsShiftDown())
	{
		// SnapTimeToNearestKey will return ScrubTime unmodified if there is no key within range.
		ScrubTime = SnapTimeToNearestKey(MouseEvent, RangeToScreen, CursorPos.X, ScrubTime);
	}

	return ScrubTime;
}

FFrameTime FSequencerTimeSliderController::ComputeFrameTimeFromMouse(const FGeometry& Geometry, FVector2D ScreenSpacePosition, FScrubRangeToScreen RangeToScreen, bool CheckSnapping) const
{
	FVector2D CursorPos  = Geometry.AbsoluteToLocal( ScreenSpacePosition );
	double    MouseValue = RangeToScreen.LocalXToInput( CursorPos.X );

	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return MouseValue * GetTickResolution();
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (CheckSnapping && SequencerSettings && SequencerSettings->GetForceWholeFrames())
	{
		FFrameNumber        SnappedFrameNumber = (MouseValue * GetDisplayRate()).FloorToFrame();
		FQualifiedFrameTime RoundedPlayFrame   = FQualifiedFrameTime(SnappedFrameNumber, GetDisplayRate());
		return RoundedPlayFrame.ConvertTo(GetTickResolution());
	}
	else
	{
		return MouseValue * GetTickResolution();
	}
}

FSequencerTimeSliderController::FScrubberMetrics FSequencerTimeSliderController::GetHitTestScrubPixelMetrics(const FScrubRangeToScreen& RangeToScreen) const
{
	static const float DragToleranceSlateUnits = 2.f, MouseTolerance = 2.f;
	return GetScrubPixelMetrics(FQualifiedFrameTime(TimeSliderArgs.ScrubPosition.Get(), GetTickResolution()), RangeToScreen, DragToleranceSlateUnits + MouseTolerance);
}

FSequencerTimeSliderController::FScrubberMetrics FSequencerTimeSliderController::GetScrubPixelMetrics(const FQualifiedFrameTime& ScrubTime, const FScrubRangeToScreen& RangeToScreen, float DilationPixels) const
{
	static constexpr float MinScrubSize = 14.f;
	static constexpr float HalfMinScrubSize = MinScrubSize * .5f;

	const FFrameRate DisplayRate = GetDisplayRate();
	const FFrameNumber Frame = ScrubTime.ConvertTo(DisplayRate).FloorToFrame();

	float FrameStartPixel = RangeToScreen.InputToLocalX(Frame / DisplayRate);
	float FrameEndPixel = RangeToScreen.InputToLocalX((Frame + 1) / DisplayRate) - 1.f;
	{
		float RoundedStartPixel = FMath::RoundToInt(FrameStartPixel);
		FrameEndPixel -= (FrameStartPixel - RoundedStartPixel);

		FrameStartPixel = RoundedStartPixel;
		FrameEndPixel   = FMath::Max(FrameEndPixel, FrameStartPixel + 1);
	}

	// Store off the pixel width of the frame
	FScrubberMetrics Metrics;
	Metrics.FrameExtentsPx = TRange<float>(
		FrameStartPixel - DilationPixels,
		FrameEndPixel + DilationPixels
	);

	// Set the style of the scrub handle
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	Metrics.Style = Sequencer.IsValid()
		? Sequencer->GetScrubStyle()
		: ESequencerScrubberStyle::Vanilla;

	// Always draw the extents on the section area for frame block styles
	Metrics.bDrawExtents = Metrics.Style == ESequencerScrubberStyle::FrameBlock;

	// If it's vanilla style or too small to show the frame width, set that up
	if (Metrics.Style == ESequencerScrubberStyle::Vanilla
		|| FrameEndPixel - FrameStartPixel < MinScrubSize)
	{
		Metrics.Style = ESequencerScrubberStyle::Vanilla;

		const float ScrubPixel = RangeToScreen.InputToLocalX(ScrubTime.AsSeconds());
		Metrics.HandleRangePx = TRange<float>(
			ScrubPixel - HalfMinScrubSize - DilationPixels,
			ScrubPixel + HalfMinScrubSize + DilationPixels
		);
	}
	else
	{
		Metrics.HandleRangePx = Metrics.FrameExtentsPx;
	}

	return Metrics;
}

void FSequencerTimeSliderController::DrawTicks(FSlateWindowElementList& OutDrawElements, const TRange<double>& ViewRange, const FScrubRangeToScreen& RangeToScreen, FDrawTickArgs& InArgs) const
{
	using namespace UE::Sequencer;

	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	TViewModelPtr<IClockExtension> Clock = Sequencer->GetViewModel()->GetRootSequenceModel().ImplicitCast();

	if (Clock && Clock->DrawTicks(Sequencer, OutDrawElements, ViewRange, RangeToScreen, InArgs))
	{
		return;
	}

	DrawLinearTicks(OutDrawElements, ViewRange, RangeToScreen, InArgs);
}

void FSequencerTimeSliderController::DrawLinearTicks(FSlateWindowElementList& OutDrawElements, const TRange<double>& ViewRange, const FScrubRangeToScreen& RangeToScreen, FDrawTickArgs& InArgs) const
{
	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	FFrameRate     TickResolution  = GetTickResolution();
	FFrameRate     DisplayRate     = GetDisplayRate();
	FPaintGeometry PaintGeometry   = InArgs.AllottedGeometry.ToPaintGeometry();
	FSlateFontInfo TickFrameFont = FCoreStyle::GetDefaultFontStyle("Regular", 8);

	double MajorGridStep  = 0.0;
	int32  MinorDivisions = 0;
	if (!Sequencer->GetGridMetrics(InArgs.AllottedGeometry.Size.X, ViewRange.GetLowerBoundValue(), ViewRange.GetUpperBoundValue(), MajorGridStep, MinorDivisions))
	{
		return;
	}

	if (InArgs.bOnlyDrawMajorTicks)
	{
		MinorDivisions = 0;
	}

	TArray<FVector2D> LinePoints;
	LinePoints.SetNumUninitialized(2);

	const bool bAntiAliasLines = false;

	const double FirstMajorLine = FMath::FloorToDouble(ViewRange.GetLowerBoundValue() / MajorGridStep) * MajorGridStep;
	const double LastMajorLine  = FMath::CeilToDouble(ViewRange.GetUpperBoundValue() / MajorGridStep) * MajorGridStep;

	const float  FlooredScrubPx  = RangeToScreen.InputToLocalX(ConvertFrameTime(TimeSliderArgs.ScrubPosition.Get(), TickResolution, GetDisplayRate()).FloorToFrame() / DisplayRate);

	TSharedPtr<INumericTypeInterface<double>> NumericTypeInterface = Sequencer->GetNumericTypeInterface();

	for (double CurrentMajorLine = FirstMajorLine; CurrentMajorLine < LastMajorLine; CurrentMajorLine += MajorGridStep)
	{
		float MajorLinePx = RangeToScreen.InputToLocalX( CurrentMajorLine );

		LinePoints[0] = FVector2D( MajorLinePx, InArgs.TickOffset );
		LinePoints[1] = FVector2D( MajorLinePx, InArgs.TickOffset + InArgs.MajorTickHeight );

		// Draw each tick mark
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			InArgs.StartLayer,
			PaintGeometry,
			LinePoints,
			InArgs.DrawEffects,
			InArgs.TickColor,
			bAntiAliasLines
		);

		if (!InArgs.bOnlyDrawMajorTicks && !FMath::IsNearlyEqual(MajorLinePx, FlooredScrubPx, 3.f))
		{
			FString FrameString = NumericTypeInterface->ToString((CurrentMajorLine * TickResolution).RoundToFrame().Value);

			// Space the text between the tick mark but slightly above
			const float LabelOffsetY = InArgs.bMirrorLabels
				? InArgs.TickOffset + 1.f
				: FMath::Abs(InArgs.AllottedGeometry.Size.Y - (InArgs.MajorTickHeight + ScrubConstants::MajorTickLabelInset));
			const FVector2D TextOffset(MajorLinePx + 5.f, LabelOffsetY);

			FSlateDrawElement::MakeText(
				OutDrawElements,
				InArgs.StartLayer + 1, 
				InArgs.AllottedGeometry.ToPaintGeometry(InArgs.AllottedGeometry.Size, FSlateLayoutTransform(TextOffset)), 
				FrameString, 
				TickFrameFont,
				InArgs.DrawEffects,
				InArgs.TickColor * .65f 
			);
		}

		for (int32 Step = 1; Step < MinorDivisions; ++Step)
		{
			// Compute the size of each tick mark.  If we are half way between to visible values display a slightly larger tick mark
			const float MinorTickHeight = ( (MinorDivisions % 2 == 0) && (Step % (MinorDivisions/2)) == 0 ) ? 6.0f : 2.0f;
			const float MinorLinePx = RangeToScreen.InputToLocalX( CurrentMajorLine + Step*MajorGridStep/MinorDivisions );

			const float MinorTickOffsetY = InArgs.bMirrorLabels
				? InArgs.TickOffset
				: InArgs.TickOffset + InArgs.MajorTickHeight - MinorTickHeight;
			LinePoints[0] = FVector2D(MinorLinePx, MinorTickOffsetY);
			LinePoints[1] = FVector2D(MinorLinePx, LinePoints[0].Y + MinorTickHeight);

			// Draw each sub mark
			FSlateDrawElement::MakeLines(
				OutDrawElements,
				InArgs.StartLayer,
				PaintGeometry,
				LinePoints,
				InArgs.DrawEffects,
				InArgs.TickColor,
				bAntiAliasLines
			);
		}
	}
}

void FSequencerTimeSliderController::DrawHorizontalTrackSeparatorLines(FSlateWindowElementList& OutDrawElements, FDrawTickArgs& InArgs) const
{
	using namespace UE::Sequencer;

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const TSharedPtr<SSequencer> SequencerWidget = Sequencer->GetUnderlyingSequencerWidget();
	if (!SequencerWidget.IsValid())
	{
		return;
	}

	const TSharedPtr<SOutlinerView> TreeViewWidget = SequencerWidget->GetTreeView();
	if (!TreeViewWidget.IsValid())
	{
		return;
	}

	const TSharedPtr<SOutlinerView> OutlinerViewWidget = Sequencer->GetOutlinerViewWidget();
	if (!OutlinerViewWidget.IsValid())
	{
		return;
	}

	TArray<TViewModelPtr<IOutlinerExtension>> VisibleItems;
	OutlinerViewWidget->GetVisibleItems(VisibleItems);

	for (const TViewModelPtr<IOutlinerExtension>& Item : VisibleItems)
	{
		FViewModelPtr ItemModel = Item.AsModel();

		if (!ItemModel.IsValid() || ItemModel->IsA<FOutlinerSpacer>())
		{
			continue;
		}

		// Get the vertical position and height of this item
		const TViewModelPtr<IGeometryExtension> GeometryExtension = ItemModel->CastThisShared<IGeometryExtension>();
		if (!GeometryExtension.IsValid())
		{
			continue;
		}

		if (const TSharedPtr<FViewModel> NextSibling = ItemModel->GetNextSibling())
		{
			const TViewModelPtr<IGeometryExtension> NextSiblingGeometry = NextSibling->CastThisShared<IGeometryExtension>();
			if (!NextSiblingGeometry.IsValid())
			{
				continue;
			}
		}

		// Convert virtual geometry to physical screen space
		const FVirtualGeometry ItemGeometry = GeometryExtension->GetVirtualGeometry();
		const float ItemBottom = TreeViewWidget->VirtualToPhysical(ItemGeometry.GetTop() + ItemGeometry.GetNestedHeight());

		// Draw a horizontal line at the bottom of this item
		TArray<FVector2D> LinePoints;
		LinePoints.AddUninitialized(2);
		LinePoints[0] = FVector2D(0.f, ItemBottom);
		LinePoints[1] = FVector2D(InArgs.AllottedGeometry.Size.X, ItemBottom);

		FSlateDrawElement::MakeLines(
			OutDrawElements,
			InArgs.StartLayer,
			InArgs.AllottedGeometry.ToPaintGeometry(),
			LinePoints,
			InArgs.DrawEffects,
			InArgs.TickColor,
			false
		);
	}
}

int32 FSequencerTimeSliderController::DrawScalingAnchors(const FGeometry& AllottedGeometry, const FScrubRangeToScreen& RangeToScreen, FSlateWindowElementList& OutDrawElements, int32 LayerId, const ESlateDrawEffect& DrawEffects) const
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings || !SequencerSettings->GetShowScalingAnchors())
	{
		return LayerId;
	}

	const UMovieSceneSequence* const FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FocusedSequence)
	{
		return LayerId;
	}

	const UMovieScene* const MovieScene = FocusedSequence->GetMovieScene();
	if (!MovieScene)
	{
		return LayerId;
	}

	const UMovieSceneScalingAnchors* const Anchors = MovieScene->FindDecoration<UMovieSceneScalingAnchors>();
	if (!Anchors)
	{
		return LayerId;
	}

	TArray<FVector2f> LinePoints;
	for (const TPair<FGuid, FMovieSceneScalingAnchor>& Pair : Anchors->GetCurrentAnchors())
	{
		const double StartSeconds = Pair.Value.Position / GetTickResolution();
		const float  StartLinePos = RangeToScreen.InputToLocalX(StartSeconds);

		LinePoints.Reset(2);
		LinePoints.Emplace(FVector2f(StartLinePos, 0.0f));
		LinePoints.Emplace(FVector2f(StartLinePos, FMath::FloorToFloat(AllottedGeometry.Size.Y)));

		FSlateDrawElement::MakeDashedLines(
			OutDrawElements,
			LayerId,
			AllottedGeometry.ToPaintGeometry(),
			MoveTemp(LinePoints),
			DrawEffects,
			FLinearColor::Yellow.CopyWithNewOpacity(0.25f)
		);

		if (Pair.Value.Duration > 0)
		{
			const double EndSeconds = (Pair.Value.Position + Pair.Value.Duration) / GetTickResolution();
			const float  EndLinePos = RangeToScreen.InputToLocalX(EndSeconds);

			LinePoints.Reset(2);
			LinePoints.Emplace(FVector2f(EndLinePos, 0.0f));
			LinePoints.Emplace(FVector2f(EndLinePos, FMath::FloorToFloat(AllottedGeometry.Size.Y)));

			FSlateDrawElement::MakeDashedLines(
				OutDrawElements,
				LayerId,
				AllottedGeometry.ToPaintGeometry(),
				MoveTemp(LinePoints),
				DrawEffects,
				FLinearColor::Yellow.CopyWithNewOpacity(0.25f)
			);
		}
	}

	return LayerId + 1;
}

int32 FSequencerTimeSliderController::DrawMarkedFrames(const FGeometry& InGeometry,
	const FScrubRangeToScreen& InRangeToScreen,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const ESlateDrawEffect& InDrawEffects,
	const bool bInDrawLabels,
	const bool bInDrawMarkRangeFill,
	const bool bInOffsetRowsForSimpleView,
	const bool bInShortenVerticalLines,
	const TArray<FMovieSceneMarkedFrame>* InMarkedFrames,
	const TArray<FMovieSceneMarkedFrame>* InGlobalMarkedFrames,
	const UE::Sequencer::FScopedMarkedFrameLayout* InPrebuiltLayout) const
{
	using namespace UE::Sequencer;

	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return LayerId;
	}

	const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
	if (!ViewModel.IsValid())
	{
		return LayerId;
	}

	const TSharedPtr<FSequencerSelection> SequencerSelection = ViewModel->GetSelection();
	if (!SequencerSelection.IsValid())
	{
		return LayerId;
	}

	const EMarkedFrameDisplayMode MarkedFrameDisplayMode = GetMarkedFrameDisplayMode();
	if (MarkedFrameDisplayMode == EMarkedFrameDisplayMode::Hidden)
	{
		return LayerId;
	}

	// A caller that already fetched the arrays and built the row layout for its band height passes
	// them in, so the paint does not fetch and row-pack a second time
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InMarkedFrames ? *InMarkedFrames : TimeSliderArgs.MarkedFrames.Get();
	const TArray<FMovieSceneMarkedFrame>& GlobalMarkedFrames = InGlobalMarkedFrames ? *InGlobalMarkedFrames : TimeSliderArgs.GlobalMarkedFrames.Get();
	if (MarkedFrames.Num() < 1 && GlobalMarkedFrames.Num() < 1)
	{
		return LayerId;
	}

	const FFrameRate TickResolution = GetTickResolution();

	TOptional<FScopedMarkedFrameLayout> LocalMarkedFrameLayout;
	if (!InPrebuiltLayout)
	{
		// Row layout only applies to the labeled band view. The track-area pass draws full-height lines.
		const bool bBuildRows = bInDrawLabels;
		LocalMarkedFrameLayout.Emplace(GlobalMarkedFrames, MarkedFrames, MarkedFrameDisplayMode, ScrubConstants::MarkedFrameLayerHeight, bBuildRows);
	}
	const FScopedMarkedFrameLayout& MarkedFrameLayout = InPrebuiltLayout ? *InPrebuiltLayout : LocalMarkedFrameLayout.GetValue();
	const bool bUseRangeRows = MarkedFrameLayout.FitsRows(InGeometry.Size.Y);

	const bool bHasMarkRanges = FScopedMarkedFrameLayout::ContainsMarkedFrameRange(GlobalMarkedFrames)
		|| FScopedMarkedFrameLayout::ContainsMarkedFrameRange(MarkedFrames);

	struct FMarkedFrameDrawItem
	{
		const FMovieSceneMarkedFrame* MarkedFrame = nullptr;
		int32 MarkIndex = INDEX_NONE;
		int32 RowIndex = 0;
		int32 DrawPriority = 0;
		bool bIsGlobal = false;
		bool bIsHovered = false;
		bool bIsSelected = false;
	};

	TArray<FMarkedFrameDrawItem> DrawItems;
	DrawItems.Reserve(MarkedFrames.Num() + GlobalMarkedFrames.Num());

	auto AddDrawItems = [this, bUseRangeRows, &DrawItems, &MarkedFrameLayout, &SequencerSelection]
		(const TArray<FMovieSceneMarkedFrame>& InMarkedFrames, const bool bInIsGlobal)
	{
		for (int32 MarkIndex = 0; MarkIndex < InMarkedFrames.Num(); ++MarkIndex)
		{
			const FMovieSceneMarkedFrame& MarkedFrame = InMarkedFrames[MarkIndex];
			const bool bIsHovered = !bInIsGlobal && (HoverMarkIndex == MarkIndex || HoverMarkedFrameRangeIndex == MarkIndex);
			const bool bIsSelected = !bInIsGlobal && SequencerSelection->MarkedFrames.IsSelected(MarkIndex);

			FMarkedFrameDrawItem& Item = DrawItems.AddDefaulted_GetRef();
			Item.MarkedFrame = &MarkedFrame;
			Item.MarkIndex = MarkIndex;
			Item.bIsGlobal = bInIsGlobal;
			Item.bIsHovered = bIsHovered;
			Item.bIsSelected = bIsSelected;
			// Hover is deliberately not part of DrawPriority. The sort below compares bIsHovered as its own
			// first key, so DrawPriority is only ever consulted between items with the same hover state.
			Item.DrawPriority = (bInIsGlobal ? 0 : 10) + (bIsSelected ? 10 : 0);

			if (bUseRangeRows)
			{
				Item.RowIndex = MarkedFrameLayout.GetMarkRowIndex(MarkedFrame, bInIsGlobal, MarkIndex);
			}
		}
	};

	AddDrawItems(GlobalMarkedFrames, true);
	AddDrawItems(MarkedFrames, false);

	DrawItems.Sort([](const FMarkedFrameDrawItem& InA, const FMarkedFrameDrawItem& InB)
		{
			if (InA.bIsHovered != InB.bIsHovered)
			{
				return !InA.bIsHovered;
			}
			if (InA.RowIndex != InB.RowIndex)
			{
				return InA.RowIndex < InB.RowIndex;
			}
			// Global marks draw below local ones, and within each source mark ranges draw below single
			// marks, so a mark range that starts on a single mark's frame does not cover it. The hover
			// key above still wins, a hovered mark range draws over an unhovered single mark. In the row
			// display modes the rows already order them, this is what carries it in Stack and in a band
			// too short for its rows.
			const int32 DrawOrderKeyA = (InA.bIsGlobal ? 0 : 2) + (InA.MarkedFrame->IsRange() ? 0 : 1);
			const int32 DrawOrderKeyB = (InB.bIsGlobal ? 0 : 2) + (InB.MarkedFrame->IsRange() ? 0 : 1);
			if (DrawOrderKeyA != DrawOrderKeyB)
			{
				return DrawOrderKeyA < DrawOrderKeyB;
			}
			if (InA.DrawPriority != InB.DrawPriority)
			{
				return InA.DrawPriority < InB.DrawPriority;
			}
			return InA.MarkIndex < InB.MarkIndex;
		});

	const FLinearColor DefaultMarkedFrameColor = SequencerSettings->GetMarkedFrameColor();
	const FSlateBrush* const WhiteBrush = FAppStyle::GetBrush(TEXT("WhiteBrush"));
	const FSlateBrush* const LabelLeftBrush = FAppStyle::GetBrush(TEXT("Sequencer.MarkedFrame.LabelLeft"));
	const FSlateBrush* const LabelRightBrush = FAppStyle::GetBrush(TEXT("Sequencer.MarkedFrame.LabelRight"));

	for (const FMarkedFrameDrawItem& DrawItem : DrawItems)
	{
		const FMovieSceneMarkedFrame& MarkedFrame = *DrawItem.MarkedFrame;
		double Seconds = MarkedFrame.GetStartFrame() / TickResolution;

		const bool bIsMarkHovered = !DrawItem.bIsGlobal && HoverMarkIndex == DrawItem.MarkIndex;
		const bool bIsMarkRangeHovered = !DrawItem.bIsGlobal && HoverMarkedFrameRangeIndex == DrawItem.MarkIndex;
		const bool bIsHovered = bIsMarkHovered || bIsMarkRangeHovered;
		const bool bIsMarkRange = MarkedFrame.IsRange();
		const bool bUseMarkHoverVisuals = bIsMarkHovered && !bIsMarkRange;
		const bool bUseMarkSelectionVisuals = DrawItem.bIsSelected && !bIsMarkRange;
		const bool bUseMarkRangeEdgeVisuals = bIsMarkRange && (bIsMarkRangeHovered || DrawItem.bIsSelected);

		// Get a selected color that's the marked frame color but at full opacity, full brightness, and a bit desaturated if it's
		// already bright to begin with
		FLinearColor MarkedFrameColor = DefaultMarkedFrameColor;
#if WITH_EDITORONLY_DATA
		if (MarkedFrame.bUseCustomColor)
		{
			MarkedFrameColor = MarkedFrame.CustomColor;
		}
#endif
		const FLinearColor MarkedFrameColorHSV = MarkedFrameColor.CopyWithNewOpacity(1.f).LinearRGBToHSV();
		const FLinearColor SelectedColor = FLinearColor::LerpUsingHSV(
			MarkedFrameColorHSV,
			FLinearColor(
				MarkedFrameColorHSV.R,
				MarkedFrameColorHSV.G * (1.f - MarkedFrameColorHSV.B),
				1.f),
			0.5f)
			.HSVToLinearRGB();

		const FLinearColor DrawColor = DrawItem.bIsGlobal
			? MarkedFrameColor.Desaturate(0.25f)
			: (DrawItem.bIsSelected ? SelectedColor : MarkedFrameColor);
		const float LinePos = InRangeToScreen.InputToLocalX(Seconds);
		const float RowOffsetY = bUseRangeRows ? MarkedFrameLayout.GetRowOffset(DrawItem.RowIndex, InGeometry.Size.Y) : 0.f;
		const bool bOffsetDrawRowUp = bInDrawLabels
			&& bInOffsetRowsForSimpleView
			&& (MarkedFrameDisplayMode == EMarkedFrameDisplayMode::Stack
				|| ((MarkedFrameDisplayMode == EMarkedFrameDisplayMode::Compact
					|| MarkedFrameDisplayMode == EMarkedFrameDisplayMode::Layer) && !bHasMarkRanges));
		const float DrawRowOffsetY = RowOffsetY - (bOffsetDrawRowUp ? 1.f : 0.f);
		const float RowHeight = bUseRangeRows
			? MarkedFrameLayout.GetRowHeight(DrawItem.RowIndex, InGeometry.Size.Y)
			: FMath::FloorToFloat(InGeometry.Size.Y);

		if (RowHeight <= 0.f)
		{
			continue;
		}

		const double EndSeconds = MarkedFrame.GetEndFrame() / TickResolution;
		const float EndLinePos = InRangeToScreen.InputToLocalX(EndSeconds);

		const float FillHeight = bInDrawLabels
			? (bUseRangeRows ? RowHeight : FMath::Min(ScrubConstants::MarkedFrameLayerHeight, RowHeight))
			: 0.f;

		if (FillHeight > 0.f && bInDrawMarkRangeFill && EndLinePos - LinePos > 0.f)
		{
			const float NewOpacity = (bIsHovered || DrawItem.bIsSelected)
				? ScrubConstants::MarkedFrameRangeHoveredFillOpacity : ScrubConstants::MarkedFrameRangeFillOpacity;

			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId + 1,
				InGeometry.ToPaintGeometry(
					FVector2f(EndLinePos - LinePos, FillHeight),
					FSlateLayoutTransform(FVector2D(LinePos, DrawRowOffsetY))
				),
				WhiteBrush,
				InDrawEffects,
				DrawColor.CopyWithNewOpacity(NewOpacity)
			);
		}

		const float AccentLineOffsetY = DrawRowOffsetY;
		const float AccentLineHeight = bInDrawLabels
			? FMath::Max(0.f, FMath::FloorToFloat(InGeometry.Size.Y) - AccentLineOffsetY) : RowHeight;
		const float AccentLineEndInset = bInShortenVerticalLines ? 1.f : 0.f;

		const float MarkedFrameLineThickness = (bUseMarkSelectionVisuals || bUseMarkRangeEdgeVisuals)
			? ScrubConstants::MarkedFrameEmphasizedLineThickness : ScrubConstants::MarkedFrameLineThickness;
		const float LineThickness = bIsHovered ? ScrubConstants::MarkedFrameHoveredLineThickness : MarkedFrameLineThickness;
		const float EndLineY = AccentLineOffsetY + AccentLineHeight - AccentLineEndInset;

		TArray<FVector2D> LinePoints;
		LinePoints.AddUninitialized(2);
		LinePoints[0] = FVector2D(LinePos, AccentLineOffsetY);
		LinePoints[1] = FVector2D(LinePos, FMath::Max(AccentLineOffsetY, EndLineY));

		FSlateDrawElement::MakeLines(
			OutDrawElements,
			LayerId + 1,
			InGeometry.ToPaintGeometry(),
			LinePoints,
			InDrawEffects,
			DrawColor,
			false,
			LineThickness
		);

		if (bIsMarkRange && EndLinePos > LinePos)
		{
			LinePoints[0] = FVector2D(EndLinePos, AccentLineOffsetY);
			LinePoints[1] = FVector2D(EndLinePos, FMath::Max(AccentLineOffsetY, EndLineY));

			FSlateDrawElement::MakeLines(
				OutDrawElements,
				LayerId + 1,
				InGeometry.ToPaintGeometry(),
				LinePoints,
				InDrawEffects,
				DrawColor,
				false,
				LineThickness
			);
		}

		FString LabelString = MarkedFrame.Label;
		if (bInDrawLabels && !LabelString.IsEmpty())
		{
			// Draw the label next to the marked frame line
			bool bDrawLeft;
			FVector2D TextPosition, TextSize;
			GetMarkLabelGeometry(InGeometry, InRangeToScreen, MarkedFrame, TextPosition, TextSize, bDrawLeft);
			TextPosition.Y += DrawRowOffsetY;

			const FSlateBrush* LabelBrush = bDrawLeft ? LabelLeftBrush : LabelRightBrush;

			if (bUseMarkHoverVisuals || bUseMarkSelectionVisuals)
			{
				const float LabelBoxWidth = TextSize.X + ScrubConstants::MarkLabelBoxMargin + ScrubConstants::MarkLabelBoxWideMargin;
				const float LabelBoxPosX = bDrawLeft ? LinePos - LabelBoxWidth : LinePos;

				// Match the mark range fill height so a hovered/selected mark's background reads at the same height as a mark range
				FSlateDrawElement::MakeBox(
					OutDrawElements,
					LayerId + 1,
					InGeometry.ToPaintGeometry(
						FVector2D(LabelBoxWidth, FillHeight),
						FSlateLayoutTransform(FVector2D(LabelBoxPosX, DrawRowOffsetY))),
					LabelBrush,
					InDrawEffects,
					DrawColor.CopyWithNewOpacity(.3f)
				);
			}

			FSlateDrawElement::MakeText(
				OutDrawElements,
				LayerId + 1,
				InGeometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(TextPosition)),
				LabelString,
				(bUseMarkHoverVisuals || bUseMarkSelectionVisuals) ? SmallBoldLayoutFont : SmallLayoutFont,
				InDrawEffects,
				DrawColor
			);
		}
	}

	return LayerId + 1;
}

int32 FSequencerTimeSliderController::DrawVerticalFrames(const FGeometry& AllottedGeometry, const FScrubRangeToScreen& RangeToScreen, FSlateWindowElementList& OutDrawElements, int32 LayerId, const ESlateDrawEffect& DrawEffects) const
{
	TSet<FFrameNumber> VerticalFrames = TimeSliderArgs.VerticalFrames.Get();
	if (VerticalFrames.Num() < 1)
	{
		return LayerId;
	}

	for (FFrameNumber TickFrame : VerticalFrames)
	{
		double Seconds = TickFrame / GetTickResolution();

		const float  LinePos = RangeToScreen.InputToLocalX(Seconds);
		TArray<FVector2D> LinePoints;
		LinePoints.AddUninitialized(2);
		LinePoints[0] = FVector2D(LinePos, 0.0f);
		LinePoints[1] = FVector2D(LinePos, FMath::FloorToFloat(AllottedGeometry.Size.Y));

		FSlateDrawElement::MakeLines(
			OutDrawElements,
			LayerId + 1,
			AllottedGeometry.ToPaintGeometry(),
			LinePoints,
			DrawEffects,
			FLinearColor(0.7f, 0.7f, 0.f, 0.4f),
			false
		);
	}

	return LayerId + 1;
}

int32 FSequencerTimeSliderController::OnPaintTimeSlider( bool bMirrorLabels, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled ) const
{
	using namespace UE::Sequencer;

	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return LayerId;
	}

	const bool bEnabled = bParentEnabled;
	const ESlateDrawEffect DrawEffects = bEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;

	TRange<double> LocalViewRange      = GetViewRange();
	const float    LocalViewRangeMin   = LocalViewRange.GetLowerBoundValue();
	const float    LocalViewRangeMax   = LocalViewRange.GetUpperBoundValue();
	const float    LocalSequenceLength = LocalViewRangeMax-LocalViewRangeMin;
	
	FVector2D Scale = FVector2D(1.0f,1.0f);
	if ( LocalSequenceLength > 0)
	{
		// draw tick marks
		const float MajorTickHeight = GetMajorTickHeight();

		// Fetch the mark arrays and build the row layout once, shared by the band height here and the
		// DrawMarkedFrames call below
		const EMarkedFrameDisplayMode PaintMarkedFrameDisplayMode = GetMarkedFrameDisplayMode();
		const TArray<FMovieSceneMarkedFrame>& PaintMarkedFrames = TimeSliderArgs.MarkedFrames.Get();
		const TArray<FMovieSceneMarkedFrame>& PaintGlobalMarkedFrames = TimeSliderArgs.GlobalMarkedFrames.Get();
		const UE::Sequencer::FScopedMarkedFrameLayout PaintMarkedFrameLayout(PaintGlobalMarkedFrames, PaintMarkedFrames
			, PaintMarkedFrameDisplayMode, ScrubConstants::MarkedFrameLayerHeight, /*bInBuildRows=*/true);
		const float MarkedFrameLayerHeight = GetMarkedFrameLayerHeight(GetMarkedFrameBandRowCount(PaintMarkedFrameLayout));
		const FMarkedFrameBandGeometry BandGeometry = FMarkedFrameBandGeometry::Compute(AllottedGeometry, MarkedFrameLayerHeight, MajorTickHeight);
		// A mirrored time slider draws its tick labels along its top edge, where the mark rows draw too. The
		// bottom time slider has no room for a band to separate them, so mark range bodies go unfilled there
		// rather than painted over the frame numbers. Hovered and selected single marks keep their label box.
		const bool bDrawMarkRangeFill = BandGeometry.bUseBand || !bMirrorLabels;

		FScrubRangeToScreen RangeToScreen( LocalViewRange, BandGeometry.BaseGeometry.Size );
		FScrubRangeToScreen MarkedFrameRangeToScreen( LocalViewRange, BandGeometry.ContentGeometry.Size );

		FDrawTickArgs Args;
		{
			Args.AllottedGeometry = BandGeometry.BaseGeometry;
			Args.bMirrorLabels = bMirrorLabels;
			Args.bOnlyDrawMajorTicks = false;
			Args.TickColor = FLinearColor::White;
			Args.CullingRect = MyCullingRect;
			Args.DrawEffects = DrawEffects;
			Args.StartLayer = LayerId;
			Args.TickOffset = bMirrorLabels ? 0.0f : FMath::Abs(BandGeometry.BaseGeometry.Size.Y - MajorTickHeight);
			Args.MajorTickHeight = MajorTickHeight;
		}

		DrawTicks( OutDrawElements, LocalViewRange, RangeToScreen, Args );

		// draw playback & selection range
		FPaintPlaybackRangeArgs PlaybackRangeArgs(
			bMirrorLabels ? FAppStyle::GetBrush("Sequencer.Timeline.PlayRange_Bottom_L") : FAppStyle::GetBrush("Sequencer.Timeline.PlayRange_Top_L"),
			bMirrorLabels ? FAppStyle::GetBrush("Sequencer.Timeline.PlayRange_Bottom_R") : FAppStyle::GetBrush("Sequencer.Timeline.PlayRange_Top_R"),
			6.f
		);

		// Draw only the excluded range overlays here, below the marked frame band. The range markers and hash
		// marks are drawn after DrawMarkedFrames (below) so they sit above the band instead of being occluded by
		// it. Calling the full DrawPlaybackRange/DrawSubSequenceRange composites here too would paint those markers
		// a second time (translucent double-blend).
		LayerId = DrawPlaybackRangeExcludedRegions(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, PlaybackRangeArgs);
		LayerId = DrawSubSequenceRangeExcludedRegions(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, PlaybackRangeArgs);

		LayerId = DrawMarkedFrames(BandGeometry.ContentGeometry, MarkedFrameRangeToScreen, OutDrawElements, LayerId, DrawEffects, /*bInDrawLabels=*/true, bDrawMarkRangeFill, /*bInOffsetRowsForSimpleView=*/false, /*bInShortenVerticalLines=*/false, &PaintMarkedFrames, &PaintGlobalMarkedFrames, &PaintMarkedFrameLayout);

		LayerId = DrawPlaybackRangeMarkers(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, PlaybackRangeArgs);
		LayerId = DrawSubSequenceRangeMarkers(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, PlaybackRangeArgs);
		LayerId = DrawSubSequenceRangeHashMarks(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, PlaybackRangeArgs);

		PlaybackRangeArgs.SolidFillOpacity = 0.05f;
		LayerId = DrawSelectionRange(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, PlaybackRangeArgs);

		// Draw the scrub handle above every range composite. The handle wins the click over everything
		// it overlaps, so it draws on top of everything.
		FQualifiedFrameTime ScrubPosition = FQualifiedFrameTime(TimeSliderArgs.ScrubPosition.Get(), GetTickResolution());
		FScrubberMetrics    ScrubMetrics  = GetScrubPixelMetrics(ScrubPosition, RangeToScreen);
		const float         HandleStart   = ScrubMetrics.HandleRangePx.GetLowerBoundValue();
		const float         HandleEnd     = ScrubMetrics.HandleRangePx.GetUpperBoundValue();

		const int32 ArrowLayer = LayerId + 2;
		FPaintGeometry MyGeometry =	AllottedGeometry.ToPaintGeometry(
			FVector2f( HandleEnd - HandleStart, AllottedGeometry.Size.Y-1.f ),
			FSlateLayoutTransform(FVector2f( HandleStart, 1.f )) );

		const FTimeWarpTrackModel* ActiveTimeWarpTrack = nullptr;
		const TViewModelPtr<FSequenceModel> RootSequenceModel = Sequencer->GetViewModel()->GetRootSequenceModel();
		if (RootSequenceModel.IsValid())
		{
			const TSharedPtr<FSharedViewModelData> RootSharedData = RootSequenceModel->GetSharedData();
			if (RootSharedData.IsValid())
			{
				FTimeWarpTrackExtension* const TimeWarpExtension = RootSharedData->CastDynamic<FTimeWarpTrackExtension>();
				if (TimeWarpExtension)
				{
					ActiveTimeWarpTrack = TimeWarpExtension->GetActiveTimeWarpTrack();
				}
			}
		}

		const bool bIsWarped = (SequencerSettings->GetTimeWarpDisplayMode() == ESequencerTimeWarpDisplay::WarpedTime && ActiveTimeWarpTrack != nullptr);
		FLinearColor ScrubColor = bIsWarped
			? FStyleColors::AccentOrange.GetSpecifiedColor()
			: FStyleColors::AccentRed.GetSpecifiedColor();

		if (!bIsEvaluating)
		{
			ScrubColor = FStyleColors::AccentYellow.GetSpecifiedColor().CopyWithNewOpacity(.7f);
		}

		const FSlateBrush* Brush = ScrubMetrics.Style == ESequencerScrubberStyle::Vanilla
			? VanillaScrubHandleDownBrush
			: FrameBlockScrubHandleDownBrush;

		if (bMirrorLabels)
		{
			FSlateRenderTransform FlipTransform(FScale2f(1.f, -1.f), FVector2f(0.f, AllottedGeometry.Size.Y));
			MyGeometry.SetRenderTransform(
				Concatenate(
					FlipTransform,
					MyGeometry.GetAccumulatedRenderTransform()
				)
			);
		}
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			ArrowLayer,
			MyGeometry,
			Brush,
			DrawEffects,
			ScrubColor
		);

		{
			// Draw the scrub position string and the local frame string as ScrubPosition : LocalFrame where the ScrubPosition might be time in a parent sequence space
			TArray<FMovieSceneSequenceID> ParentChain = TimeSliderArgs.ScrubPositionParentChain.Get();
			const bool bValidScrubPosition = TimeSliderArgs.ScrubPositionParent.Get() != MovieSceneSequenceID::Invalid && ParentChain.Contains(TimeSliderArgs.ScrubPositionParent.Get()) && TimeSliderArgs.ScrubPositionParent.Get() != Sequencer->GetFocusedTemplateID();
			const FString ScrubPositionString = bValidScrubPosition ? FString::Format(TEXT("{0} : "), { TimeSliderArgs.ScrubPositionText.Get() }) : FString();
			const FString LocalFrameString = Sequencer->GetNumericTypeInterface()->ToString(ScrubPosition.Time.GetFrame().Value);
			const FString FullString = !ScrubPositionString.IsEmpty() ? FString::Join(TArray<FString>() = { ScrubPositionString, LocalFrameString }, TEXT(" ")) : LocalFrameString;

			const FVector2D ScrubPositionTextSize = FontMeasureService->Measure(ScrubPositionString, SmallLayoutFont);
			const FVector2D LocalFrameTextSize = FontMeasureService->Measure(LocalFrameString, SmallLayoutFont);
			const FVector2D FullTextSize = FontMeasureService->Measure(FullString, SmallLayoutFont);

			// Flip the text position if getting near the end of the view range
			static const float TextOffsetPx = 2.f;
			const bool bDrawLeft = (AllottedGeometry.Size.X - HandleEnd) < (FullTextSize.X + 14.f) - TextOffsetPx;

			float TextPosition = bDrawLeft ? HandleStart - FullTextSize.X - TextOffsetPx : HandleEnd + TextOffsetPx;
			FVector2D TextOffset = FVector2D(TextPosition, Args.bMirrorLabels ? Args.AllottedGeometry.Size.Y - FullTextSize.Y : 0.f);
			if (!ScrubPositionString.IsEmpty())
			{
				FLinearColor TextColor = FLinearColor::Yellow; // customizable

				FSlateDrawElement::MakeText(
					OutDrawElements,
					Args.StartLayer + 1,
					Args.AllottedGeometry.ToPaintGeometry(FullTextSize, FSlateLayoutTransform(TextOffset)),
					ScrubPositionString,
					SmallLayoutFont,
					Args.DrawEffects,
					TextColor
				);

				TextPosition = TextPosition + ScrubPositionTextSize.X;
				TextOffset = FVector2D(TextPosition, Args.bMirrorLabels ? Args.AllottedGeometry.Size.Y - FullTextSize.Y : 0.f);
			}

			FSlateDrawElement::MakeText(
				OutDrawElements,
				Args.StartLayer+1, 
				Args.AllottedGeometry.ToPaintGeometry(LocalFrameTextSize, FSlateLayoutTransform(TextOffset) ),
				LocalFrameString, 
				SmallLayoutFont,
				Args.DrawEffects,
				Args.TickColor
			);
		}
		
		if (MouseDragType == DRAG_SETTING_RANGE && MouseDownPosition.IsSet() && LastMousePosition.IsSet())
		{
			FFrameRate Resolution = GetTickResolution();
			FFrameTime MouseDownTime[2];

			FScrubRangeToScreen MouseDownRange(GetViewRange(), MouseDownGeometry.Size);
			MouseDownTime[0] = ComputeFrameTimeFromMouse(MouseDownGeometry, MouseDownPosition.GetValue(), MouseDownRange);
			MouseDownTime[1] = ComputeFrameTimeFromMouse(MouseDownGeometry, LastMousePosition.GetValue(), MouseDownRange);

			float      MouseStartPosX = RangeToScreen.InputToLocalX(MouseDownTime[0] / Resolution);
			float      MouseEndPosX   = RangeToScreen.InputToLocalX(MouseDownTime[1] / Resolution);

			float RangePosX = MouseStartPosX < MouseEndPosX ? MouseStartPosX : MouseEndPosX;
			float RangeSizeX = FMath::Abs(MouseStartPosX - MouseEndPosX);

			FPaintGeometry PaintGeom = AllottedGeometry.ToPaintGeometry( FVector2f(RangeSizeX, AllottedGeometry.Size.Y), FSlateLayoutTransform(FVector2f(RangePosX, 0.f)) );

			if (bMirrorLabels)
			{
				FSlateRenderTransform FlipTransform(FScale2f(1.f, -1.f), FVector2f(0.f, AllottedGeometry.Size.Y));
				PaintGeom.SetRenderTransform(
					Concatenate(
						FlipTransform,
						PaintGeom.GetAccumulatedRenderTransform()
					)
				);
			}

			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId+1,
				PaintGeom,
				VanillaScrubHandleDownBrush,
				DrawEffects,
				MouseStartPosX < MouseEndPosX ? FLinearColor(0.5f, 0.5f, 0.5f) : FLinearColor(0.25f, 0.3f, 0.3f)
			);
		}

		return ArrowLayer;
	}

	return LayerId;
}

int32 FSequencerTimeSliderController::DrawSelectionRange(const FGeometry& InGeometry,
	const FSlateRect& InCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FScrubRangeToScreen& InRangeToScreen,
	const FPaintPlaybackRangeArgs& InRangeArgs) const
{
	const TRange<FFrameNumber> SelectionTickRange = TimeSliderArgs.SelectionRange.Get();
	if (SelectionTickRange.IsEmpty())
	{
		return LayerId;
	}

	const float SelectionRangeL = GetRangeStartPixel(UE::MovieScene::DiscreteInclusiveLower(SelectionTickRange), InRangeToScreen);
	const float SelectionRangeR = GetRangeEndPixel(UE::MovieScene::DiscreteExclusiveUpper(SelectionTickRange), InRangeToScreen) - 1.f;

	const FLinearColor DrawColor = FAppStyle::GetSlateColor(TEXT("SelectionColor")).GetColor(FWidgetStyle());
	const float SelectionWidth = FMath::Max(0.f, SelectionRangeR - SelectionRangeL);

	if (InRangeArgs.SolidFillOpacity > 0.f && SelectionWidth > 0.f)
	{
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			LayerId + 1,
			InGeometry.ToPaintGeometry(
				FVector2f(SelectionWidth, InGeometry.Size.Y),
				FSlateLayoutTransform(FVector2f(SelectionRangeL, 0.f))
			),
			FAppStyle::GetBrush(TEXT("WhiteBrush")),
			ESlateDrawEffect::None,
			DrawColor.CopyWithNewOpacity(InRangeArgs.SolidFillOpacity)
		);
	}

	const float BrushWidth = FMath::Max(1.f, InRangeArgs.BrushWidth);
	const float EndBrushX = FMath::Max(SelectionRangeL, SelectionRangeR - BrushWidth);

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId + 1,
		InGeometry.ToPaintGeometry(
			FVector2f(BrushWidth, InGeometry.Size.Y),
			FSlateLayoutTransform(FVector2f(SelectionRangeL, 0.f))
		),
		InRangeArgs.StartBrush,
		ESlateDrawEffect::None,
		DrawColor
	);

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId + 1,
		InGeometry.ToPaintGeometry(
			FVector2f(BrushWidth, InGeometry.Size.Y),
			FSlateLayoutTransform(FVector2f(EndBrushX, 0.f))
		),
		InRangeArgs.EndBrush,
		ESlateDrawEffect::None,
		DrawColor
	);

	return LayerId + 1;
}

bool FSequencerTimeSliderController::AreRangesDisplayFrameAligned() const
{
	return false;
}

FFrameTime FSequencerTimeSliderController::GetRangeStartTickTime(const FFrameNumber InRangeStartTick) const
{
	if (!AreRangesDisplayFrameAligned())
	{
		return FFrameTime(InRangeStartTick);
	}

	const FFrameRate TickResolution = GetTickResolution();
	const FFrameRate DisplayRate = GetDisplayRate();

	// The range covers the whole frame it starts in, so present it from that frame's start
	const FFrameTime RangeStartDisplayTime = FFrameRate::TransformTime(FFrameTime(InRangeStartTick), TickResolution, DisplayRate);

	return FFrameRate::TransformTime(FFrameTime(RangeStartDisplayTime.FloorToFrame()), DisplayRate, TickResolution);
}

float FSequencerTimeSliderController::GetRangeStartPixel(const FFrameNumber InRangeStartTick, const FScrubRangeToScreen& InRangeToScreen) const
{
	const FFrameRate TickResolution = GetTickResolution();
	return InRangeToScreen.InputToLocalX(GetRangeStartTickTime(InRangeStartTick) / TickResolution);
}

FFrameTime FSequencerTimeSliderController::GetRangeEndTickTime(const FFrameNumber InRangeEndTick) const
{
	if (!AreRangesDisplayFrameAligned())
	{
		return FFrameTime(InRangeEndTick);
	}

	const FFrameRate TickResolution = GetTickResolution();
	const FFrameRate DisplayRate = GetDisplayRate();

	// The exclusive upper bound is the first excluded tick, so step back into the last included frame before rounding up
	const FFrameTime LastIncludedDisplayTime = FFrameRate::TransformTime(FFrameTime(InRangeEndTick - 1), TickResolution, DisplayRate);

	return FFrameRate::TransformTime(FFrameTime(LastIncludedDisplayTime.FloorToFrame() + 1), DisplayRate, TickResolution);
}

float FSequencerTimeSliderController::GetRangeEndPixel(const FFrameNumber InRangeEndTick, const FScrubRangeToScreen& InRangeToScreen) const
{
	const FFrameRate TickResolution = GetTickResolution();
	return InRangeToScreen.InputToLocalX(GetRangeEndTickTime(InRangeEndTick) / TickResolution);
}

bool FSequencerTimeSliderController::GetPlaybackRangePixels(const FScrubRangeToScreen& InRangeToScreen, float& OutRangeL, float& OutRangeR) const
{
	if (!TimeSliderArgs.PlaybackRange.IsSet())
	{
		return false;
	}

	const TRange<FFrameNumber> PlaybackRange = TimeSliderArgs.PlaybackRange.Get();

	OutRangeL = GetRangeStartPixel(UE::MovieScene::DiscreteInclusiveLower(PlaybackRange), InRangeToScreen);
	OutRangeR = GetRangeEndPixel(UE::MovieScene::DiscreteExclusiveUpper(PlaybackRange), InRangeToScreen) - 1.f;

	return true;
}

bool FSequencerTimeSliderController::GetSubSequenceRangePixels(const FScrubRangeToScreen& InRangeToScreen, float& OutRangeL, float& OutRangeR) const
{
	const TOptional<TRange<FFrameNumber>> RangeValue = TimeSliderArgs.SubSequenceRange.Get();
	if (!RangeValue.IsSet() || RangeValue->IsEmpty())
	{
		return false;
	}

	OutRangeL = GetRangeStartPixel(UE::MovieScene::DiscreteInclusiveLower(*RangeValue), InRangeToScreen) - 1;
	OutRangeR = GetRangeEndPixel(UE::MovieScene::DiscreteExclusiveUpper(*RangeValue), InRangeToScreen) + 1;

	return true;
}

int32 FSequencerTimeSliderController::DrawPlaybackRange(const FGeometry& InGeometry,
	const FSlateRect& InCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FScrubRangeToScreen& InRangeToScreen,
	const FPaintPlaybackRangeArgs& InRangeArgs) const
{
	const int32 NewLayerId = DrawPlaybackRangeMarkers(InGeometry, InCullingRect, OutDrawElements, LayerId, InRangeToScreen, InRangeArgs);
	DrawPlaybackRangeExcludedRegions(InGeometry, InCullingRect, OutDrawElements, LayerId, InRangeToScreen, InRangeArgs);
	return NewLayerId;
}

int32 FSequencerTimeSliderController::DrawPlaybackRangeMarkers(const FGeometry& InGeometry,
	const FSlateRect& InCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FScrubRangeToScreen& InRangeToScreen,
	const FPaintPlaybackRangeArgs& InRangeArgs) const
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return LayerId;
	}

	float PlaybackRangeL = 0.f;
	float PlaybackRangeR = 0.f;

	if (!GetPlaybackRangePixels(InRangeToScreen, PlaybackRangeL, PlaybackRangeR))
	{
		return LayerId;
	}

	const float BrushWidth = FMath::Max(1.f, InRangeArgs.BrushWidth);
	const float EndBrushX = FMath::Max(PlaybackRangeL, PlaybackRangeR - BrushWidth);

	const FLinearColor PlaybackRangeStartColor = SequencerSettings->GetPlaybackRangeStartColor();
	const FLinearColor PlaybackRangeEndColor = SequencerSettings->GetPlaybackRangeEndColor();
	const uint8 OpacityBlend = TimeSliderArgs.SubSequenceRange.Get().IsSet() ? 128 : 255;

	// Only draw start marker if it's within the visible area
	if (PlaybackRangeL >= 0.f && PlaybackRangeL <= InGeometry.Size.X)
	{
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			LayerId + 1,
			InGeometry.ToPaintGeometry(
				FVector2f(BrushWidth, InGeometry.Size.Y),
				FSlateLayoutTransform(FVector2f(PlaybackRangeL, 0.f))
			),
			InRangeArgs.StartBrush,
			ESlateDrawEffect::None,
			PlaybackRangeStartColor.CopyWithNewOpacity(OpacityBlend)
		);
	}

	// Only draw end marker if it's within the visible area
	if (EndBrushX >= 0.f && EndBrushX <= InGeometry.Size.X)
	{
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			LayerId + 1,
			InGeometry.ToPaintGeometry(
				FVector2f(BrushWidth, InGeometry.Size.Y),
				FSlateLayoutTransform(FVector2f(EndBrushX, 0.f))
			),
			InRangeArgs.EndBrush,
			ESlateDrawEffect::None,
			PlaybackRangeEndColor.CopyWithNewOpacity(OpacityBlend)
		);
	}

	return LayerId + 1;
}

int32 FSequencerTimeSliderController::DrawPlaybackRangeExcludedRegions(const FGeometry& InGeometry,
	const FSlateRect& InCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FScrubRangeToScreen& InRangeToScreen,
	const FPaintPlaybackRangeArgs& InRangeArgs) const
{
	if (!WeakSequencer.IsValid())
	{
		return LayerId;
	}

	float PlaybackRangeL = 0.f;
	float PlaybackRangeR = 0.f;

	if (!GetPlaybackRangePixels(InRangeToScreen, PlaybackRangeL, PlaybackRangeR))
	{
		return LayerId;
	}

	const uint8 OpacityBlend = TimeSliderArgs.SubSequenceRange.Get().IsSet() ? 128 : 255;

	// Black tint for excluded regions
	const float LeftExcludedRange = FMath::Max(0.f, PlaybackRangeL);
	const float RightExcludedRange = FMath::Max(0.f, InGeometry.Size.X - PlaybackRangeR);

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId + 1,
		InGeometry.ToPaintGeometry(
			FVector2f(LeftExcludedRange, InGeometry.Size.Y),
			FSlateLayoutTransform()
		),
		FAppStyle::GetBrush(TEXT("WhiteBrush")),
		ESlateDrawEffect::None,
		FLinearColor::Black.CopyWithNewOpacity(.3f * OpacityBlend / 255.f)
	);

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId + 1,
		InGeometry.ToPaintGeometry(
			FVector2f(RightExcludedRange, InGeometry.Size.Y),
			FSlateLayoutTransform(FVector2f(PlaybackRangeR, 0.f))
		),
		FAppStyle::GetBrush(TEXT("WhiteBrush")),
		ESlateDrawEffect::None,
		FLinearColor::Black.CopyWithNewOpacity(.3f * OpacityBlend / 255.f)
	);

	return LayerId + 1;
}

int32 FSequencerTimeSliderController::DrawSubSequenceRange(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FScrubRangeToScreen& RangeToScreen, const FPaintPlaybackRangeArgs& Args) const
{
	const int32 NewLayerId = DrawSubSequenceRangeMarkers(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, Args);
	DrawSubSequenceRangeExcludedRegions(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, Args);
	DrawSubSequenceRangeHashMarks(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, Args);
	return NewLayerId;
}

int32 FSequencerTimeSliderController::DrawSubSequenceRangeMarkers(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FScrubRangeToScreen& RangeToScreen, const FPaintPlaybackRangeArgs& Args) const
{
	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	float SubSequenceRangeL = 0.f;
	float SubSequenceRangeR = 0.f;

	if (!GetSubSequenceRangePixels(RangeToScreen, SubSequenceRangeL, SubSequenceRangeR))
	{
		return LayerId;
	}

	static const FSlateBrush* LineBrushL(FAppStyle::GetBrush(TEXT("Sequencer.Timeline.PlayRange_L")));
	static const FSlateBrush* LineBrushR(FAppStyle::GetBrush(TEXT("Sequencer.Timeline.PlayRange_R")));

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return LayerId;
	}

	const FLinearColor PlaybackRangeStartColor = SequencerSettings->GetPlaybackRangeStartColor();
	const FLinearColor PlaybackRangeEndColor = SequencerSettings->GetPlaybackRangeEndColor();

	FColor GreenTint(32, 128, 32);	// 120, 75, 50 (HSV)
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId+1,
		AllottedGeometry.ToPaintGeometry(FVector2f(Args.BrushWidth, AllottedGeometry.Size.Y), FSlateLayoutTransform(FVector2f(SubSequenceRangeL, 0.f))),
		LineBrushL,
		ESlateDrawEffect::None,
		PlaybackRangeStartColor
	);

	FColor RedTint(192, 48, 48);	// 0, 75, 75 (HSV)
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId+1,
		AllottedGeometry.ToPaintGeometry(FVector2f(Args.BrushWidth, AllottedGeometry.Size.Y), FSlateLayoutTransform(FVector2f(SubSequenceRangeR - Args.BrushWidth, 0.f))),
		LineBrushR,
		ESlateDrawEffect::None,
		PlaybackRangeEndColor
	);

	return LayerId + 1;
}

int32 FSequencerTimeSliderController::DrawSubSequenceRangeExcludedRegions(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FScrubRangeToScreen& RangeToScreen, const FPaintPlaybackRangeArgs& Args) const
{
	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	float SubSequenceRangeL = 0.f;
	float SubSequenceRangeR = 0.f;

	if (!GetSubSequenceRangePixels(RangeToScreen, SubSequenceRangeL, SubSequenceRangeR))
	{
		return LayerId;
	}

	// Black tint for excluded regions
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId+1,
		AllottedGeometry.ToPaintGeometry(FVector2f(SubSequenceRangeL, AllottedGeometry.Size.Y), FSlateLayoutTransform()),
		FAppStyle::GetBrush(TEXT("WhiteBrush")),
		ESlateDrawEffect::None,
		FLinearColor::Black.CopyWithNewOpacity(0.3f)
	);

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId+1,
		AllottedGeometry.ToPaintGeometry(FVector2f(AllottedGeometry.Size.X - SubSequenceRangeR, AllottedGeometry.Size.Y), FSlateLayoutTransform(FVector2f(SubSequenceRangeR, 0.f))),
		FAppStyle::GetBrush(TEXT("WhiteBrush")),
		ESlateDrawEffect::None,
		FLinearColor::Black.CopyWithNewOpacity(0.3f)
	);

	return LayerId + 1;
}

int32 FSequencerTimeSliderController::DrawSubSequenceRangeHashMarks(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FScrubRangeToScreen& RangeToScreen, const FPaintPlaybackRangeArgs& Args) const
{
	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	float SubSequenceRangeL = 0.f;
	float SubSequenceRangeR = 0.f;

	if (!GetSubSequenceRangePixels(RangeToScreen, SubSequenceRangeL, SubSequenceRangeR))
	{
		return LayerId;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return LayerId;
	}

	const FLinearColor PlaybackRangeStartColor = SequencerSettings->GetPlaybackRangeStartColor();
	const FLinearColor PlaybackRangeEndColor = SequencerSettings->GetPlaybackRangeEndColor();

	// Hash applied to the left and right of the sequence bounds
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId+1,
		AllottedGeometry.ToPaintGeometry(FVector2f(16.f, AllottedGeometry.Size.Y), FSlateLayoutTransform(FVector2f(SubSequenceRangeL - 16.f, 0.f))),
		FAppStyle::GetBrush(TEXT("Sequencer.Timeline.SubSequenceRangeHashL")),
		ESlateDrawEffect::None,
		PlaybackRangeStartColor
	);

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId+1,
		AllottedGeometry.ToPaintGeometry(FVector2f(16.f, AllottedGeometry.Size.Y), FSlateLayoutTransform(FVector2f(SubSequenceRangeR, 0.f))),
		FAppStyle::GetBrush(TEXT("Sequencer.Timeline.SubSequenceRangeHashR")),
		ESlateDrawEffect::None,
		PlaybackRangeEndColor
	);

	return LayerId + 1;
}

void FSequencerTimeSliderController::EndAnyInProgressTransactionalDrag()
{
	// Only the drag types whose Begin delegate opens a GEditor transaction
	// (OnPlaybackRangeBeginDrag / OnSelectionRangeBeginDrag / OnMarkBeginDrag).
	// DRAG_SCRUBBING_TIME is deliberately excluded: scrubbing isn't transactional
	// and its end path in OnMouseButtonUp_MouseDragType calls CommitScrubPosition
	// with mouse coordinates we don't have here.
	switch (MouseDragType)
	{
	case DRAG_PLAYBACK_START:
	case DRAG_PLAYBACK_END:
		TimeSliderArgs.OnPlaybackRangeEndDrag.ExecuteIfBound();
		break;
	case DRAG_SELECTION_START:
	case DRAG_SELECTION_END:
		TimeSliderArgs.OnSelectionRangeEndDrag.ExecuteIfBound();
		break;
	case DRAG_MARK:
		// Flush any pending diff before the transaction closes
		FlushPendingMarkDrag();
		TimeSliderArgs.OnMarkEndDrag.ExecuteIfBound();
		break;
	case DRAG_MARK_START:
	case DRAG_MARK_END:
		TimeSliderArgs.OnMarkEndDrag.ExecuteIfBound();
		break;
	default:
		return;
	}

	// Reset so the scrub-on-click branch in OnMouseButtonUp_MouseDragType doesn't
	// fall through and treat the interrupted drag as a click.
	MouseDragType = DRAG_NONE;
	bMouseDownInRegion = false;
}

void FSequencerTimeSliderController::OnMouseCaptureLost()
{
	DeferAbandonedDragCleanup();
}

void FSequencerTimeSliderController::OnFocusLost(SWidget& OwnerWidget, const FFocusEvent& InFocusEvent)
{
	if (UE::Sequencer::FAbandonedDragCleanup::IsMouseButtonHeld())
	{
		return;
	}

	DeferAbandonedDragCleanup();
}

bool FSequencerTimeSliderController::HasTransactionalDrag() const
{
	return MouseDragType == DRAG_PLAYBACK_START
		|| MouseDragType == DRAG_PLAYBACK_END
		|| MouseDragType == DRAG_SELECTION_START
		|| MouseDragType == DRAG_SELECTION_END
		|| MouseDragType == DRAG_MARK
		|| MouseDragType == DRAG_MARK_START
		|| MouseDragType == DRAG_MARK_END;
}

bool FSequencerTimeSliderController::HasAbandonableDrag() const
{
	// Scrubbing stays excluded, see EndAnyInProgressTransactionalDrag
	return HasTransactionalDrag() || MouseDragType == DRAG_SETTING_RANGE || bPanning;
}

void FSequencerTimeSliderController::DeferAbandonedDragCleanup()
{
	if (!HasAbandonableDrag())
	{
		return;
	}

	// A newer interaction skips this. Its ResetMouseDown owns the drag state now.
	AbandonedDragCleanup.Schedule([this]()
		{
			CleanupAbandonedDrag();
		});
}

void FSequencerTimeSliderController::CleanupAbandonedDrag()
{
	EndAnyInProgressTransactionalDrag();

	// A range zoom or pan has no transaction, but its state paints the zoom marquee and blocks the
	// next context menu until a press resets it
	if (MouseDragType == DRAG_SETTING_RANGE)
	{
		MouseDragType = DRAG_NONE;
	}

	DragMarkedFrameIndex = INDEX_NONE;
	DragMarkedFrameStartFrames.Empty();
	bDragMarkCarriesKeySelection = false;
	DragMarkRangeKeys.Empty();
	DragMarkRangeSections.Empty();
	DistanceDragged = 0.f;
	ResetMouseInput();
}

void FSequencerTimeSliderController::ResetMouseDown(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	// A new interaction owns the drag state now
	AbandonedDragCleanup.BeginDrag();

	// If a transactional drag is already in progress (e.g. user clicked RMB while
	// LMB-dragging a playback range marker), fire its End delegate now so the
	// transaction the BeginDrag opened doesn't get orphaned by the clobber below.
	EndAnyInProgressTransactionalDrag();

	const FVector2D PointerPosition = InPointerEvent.GetScreenSpacePosition();

	MouseDragType = DRAG_NONE;
	DragMarkedFrameIndex = INDEX_NONE;
	DragMarkedFrameStartFrames.Empty();
	bDragMarkCarriesKeySelection = false;
	DragMarkRangeKeys.Empty();
	DragMarkRangeSections.Empty();
	DistanceDragged = 0;
	MouseDownHoverMarkIndex = HoverMarkIndex;
	MouseDownHoverMarkedFrameRangeIndex = HoverMarkedFrameRangeIndex;
	MouseDownPlaybackRange = TimeSliderArgs.PlaybackRange.Get();
	MouseDownSelectionRange = TimeSliderArgs.SelectionRange.Get();
	MouseDownPosition = PointerPosition;
	LastMousePosition = PointerPosition;
	MouseDownGeometry = InGeometry;

	const FVector2D LocalPointerPosition = MouseDownGeometry.AbsoluteToLocal(PointerPosition);
	bMouseDownInRegion = LocalPointerPosition.Y >= 0
		&& LocalPointerPosition.Y < MouseDownGeometry.GetLocalSize().Y;
}

FReply FSequencerTimeSliderController::OnMouseButtonDown(SWidget& WidgetOwner, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	return OnMouseButtonDownImpl(WidgetOwner, InGeometry, InPointerEvent, /*bInFromTimeSlider=*/false);
}

FReply FSequencerTimeSliderController::OnTimeSliderMouseButtonDown(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	return OnMouseButtonDownImpl(OwnerWidget, InGeometry, InPointerEvent, /*bInFromTimeSlider=*/true);
}

FReply FSequencerTimeSliderController::OnMouseButtonDownImpl(SWidget& WidgetOwner, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent, const bool bInFromTimeSlider)
{
	// Hover only updates on mouse moves, so a wheel zoom without a move can leave it pointing at a
	// mark no longer under the cursor. Refresh it so ResetMouseDown snapshots current hits. The middle
	// button never starts a range handle drag, so its hover keeps the mark under a handle.
	if (bInFromTimeSlider)
	{
		UpdateMarkedFrameHover(InGeometry, InPointerEvent, /*bInIgnoreRangeHandles=*/InPointerEvent.GetEffectingButton() == EKeys::MiddleMouseButton);
	}

	ResetMouseDown(InGeometry, InPointerEvent);

	// Begin scrubbing immediately on a plain left/middle press in the scrub region, so the playhead
	// jumps to (and holds at) the click location while the button is held, matching the SimpleView
	// timeline, rather than only moving on drag or release. Presses on the playback-range or
	// selection-range handles, on a mark, on a marked frame range edge, or with Ctrl held (range
	// zoom) are left for OnMouseMove to resolve so those drags are unaffected. This mirrors the
	// drag-type determination in OnMouseMove_LeftAndMiddleMouseDown, just performed up-front on
	// mouse-down.
	const FKey EffectingButton = InPointerEvent.GetEffectingButton();
	const bool bLeftOrMiddleButton = EffectingButton == EKeys::LeftMouseButton || EffectingButton == EKeys::MiddleMouseButton;

	if (bLeftOrMiddleButton
		&& bMouseDownInRegion
		&& MouseDownPosition.IsSet()
		&& !InPointerEvent.IsControlDown())
	{
		const FAnimatedRange ViewRange = GetViewRange();
		const FScrubRangeToScreen RangeToScreen(ViewRange, InGeometry.Size);
		const FFrameRate TickResolution = GetTickResolution();
		const FFrameTime MouseDownFree = ComputeFrameTimeFromMouse(InGeometry, MouseDownPosition.GetValue(), RangeToScreen, false);
		const float MouseDownPixel = RangeToScreen.InputToLocalX(MouseDownFree / TickResolution);
		const bool bHitScrubber = GetHitTestScrubPixelMetrics(RangeToScreen).HandleRangePx.Contains(MouseDownPixel);

		const TRange<double> SelectionRange = TimeSliderArgs.SelectionRange.Get() / TickResolution;
		const TRange<double> PlaybackRange = TimeSliderArgs.PlaybackRange.Get() / TickResolution;
		const bool bLockedPlayRange = TimeSliderArgs.IsPlaybackRangeLocked.Get();
		const bool bMarksLocked = TimeSliderArgs.AreMarkedFramesLocked.Get();

		auto HitsRangeEdge = [this, &RangeToScreen, MouseDownPixel](const TRange<double>& InRange)
		{
			return HitTestRangeStart(RangeToScreen, InRange, MouseDownPixel)
				|| HitTestRangeEnd(RangeToScreen, InRange, MouseDownPixel);
		};

		const FVector2D MarkedFrameLocalPosition = InGeometry.AbsoluteToLocal(MouseDownPosition.GetValue());

		const bool bHitSelectionRangeEdge = !SelectionRange.IsEmpty() && HitsRangeEdge(SelectionRange);
		const bool bHitPlaybackRangeEdge = !bLockedPlayRange && HitsRangeEdge(PlaybackRange);

		// A press on a mark, a mark range's lines/label, or a mark range body starts a mark drag or
		// click, resolved by OnMouseMove/OnMouseButtonUp, so it must not scrub. The gates mirror the
		// drag resolution's. Range bodies and label boxes are only grabbable in the time slider band,
		// while mark and mark range lines draw full-height in the track area and stay draggable there,
		// so their hit tests are horizontal-only for track area presses.
		const TOptional<float> MarkHitPixelY = bInFromTimeSlider ? TOptional<float>(MarkedFrameLocalPosition.Y) : TOptional<float>();
		const FMarkedFrameHitTestContext MarkedFrameContext(*this);
		int32 HitMarkIndex = INDEX_NONE;
		int32 HitMarkedFrameRangeIndex = INDEX_NONE;
		const bool bHitMark = !bMarksLocked
			&& HitTestMark(InGeometry, RangeToScreen, MarkedFrameLocalPosition.X, /*bInTestLabelBox=*/bInFromTimeSlider, MarkedFrameContext, &HitMarkIndex, nullptr, MarkHitPixelY);
		const bool bHitMarkRangeBody = bInFromTimeSlider && !bMarksLocked
			&& HitTestMarkedFrameRange(InGeometry, RangeToScreen, MarkedFrameLocalPosition, MarkedFrameContext);
		const bool bHitMarkRangeEdge = !bMarksLocked
			&& HitTestMarkedFrameRangeEitherEdge(InGeometry, RangeToScreen, MarkedFrameLocalPosition.X, MarkedFrameContext, &HitMarkedFrameRangeIndex, nullptr, /*bInIncludeTimelineArea=*/true, MarkHitPixelY);

		// Track area moves never fill the hover state the click snapshots copy, so a track area press
		// stores its own line hits for the release's click handling. A press the range handles will take
		// records nothing, so the release cannot click a mark the drag would not have grabbed. The middle
		// button never starts a handle drag, so it still records its mark.
		const bool bHandlesTakeThePress = EffectingButton != EKeys::MiddleMouseButton
			&& HitTestRangeHandles(RangeToScreen, MarkedFrameLocalPosition.X);
		if (!bInFromTimeSlider && !bHandlesTakeThePress)
		{
			MouseDownHoverMarkIndex = HitMarkIndex;
			MouseDownHoverMarkedFrameRangeIndex = HitMarkedFrameRangeIndex;
		}

		// Clicking the scrub handle itself still scrubs. Any other handle/mark/range hit means this
		// press is the start of that drag or click, so defer to OnMouseMove and don't scrub.
		const bool bHitDraggableHandle = !bHitScrubber && (bHitSelectionRangeEdge || bHitPlaybackRangeEdge || bHitMark || bHitMarkRangeBody || bHitMarkRangeEdge);
		if (!bHitDraggableHandle)
		{
			MouseDragType = DRAG_SCRUBBING_TIME;
			TimeSliderArgs.OnBeginScrubberMovement.ExecuteIfBound();

			const bool bMiddleMouseButton = EffectingButton == EKeys::MiddleMouseButton;
			const FFrameTime ScrubTime = ComputeScrubTimeFromMouse(InGeometry, InPointerEvent, RangeToScreen);
			CommitScrubPosition(ScrubTime, /*bIsScrubbing=*/true, /*bEvaluate=*/!bMiddleMouseButton);

			FReply Reply = FReply::Handled().PreventThrottling();

			// Re-capturing releases first, which Slate reports to the widget as a capture loss
			if (!WidgetOwner.HasMouseCapture())
			{
				Reply.CaptureMouse(WidgetOwner.AsShared());
			}

			return Reply;
		}
	}

	return FReply::Unhandled();
}

FReply FSequencerTimeSliderController::OnMouseButtonUp_ContextMenu(SWidget& WidgetOwner, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	const FKey EffectingButton = InPointerEvent.GetEffectingButton();
	if (EffectingButton != EKeys::RightMouseButton)
	{
		return FReply::Unhandled();
	}

	if (!bPanning)
	{
		// Open a context menu if allowed
		if (ContextMenuSuppression == 0 && DistanceDragged == 0.f)
		{
			if (const TSharedPtr<SWidget> MenuContent = OpenContextMenu(InGeometry, InPointerEvent))
			{
				const TSharedRef<SWidget> MenuContentRef = MenuContent.ToSharedRef();
				const FVector2D PointerPosition = InPointerEvent.GetScreenSpacePosition();

				FSlateApplication::Get().PushMenu(
					WidgetOwner.AsShared(),
					InPointerEvent.GetEventPath() ? *InPointerEvent.GetEventPath() : FWidgetPath(),
					MenuContentRef,
					PointerPosition,
					FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu)
				);

				return FReply::Handled()
					.SetUserFocus(MenuContentRef, EFocusCause::SetDirectly)
					.ReleaseMouseCapture();
			}
		}

		// Return unhandled in case our parent wants to use our right mouse button to open a context menu
		return FReply::Unhandled().ReleaseMouseCapture();
	}

	ResetMouseInput();

	return FReply::Handled().ReleaseMouseCapture();
}

FReply FSequencerTimeSliderController::OnMouseButtonUp_MouseDragType(SWidget& WidgetOwner
	, const FGeometry& InGeometry
	, const FPointerEvent& InPointerEvent
	, const FScrubRangeToScreen& InRangeToScreen
	, const FFrameTime& InMouseTime)
{
	// Transactional drag End delegates (Playback / Selection / Mark) are fired by
	// EndAnyInProgressTransactionalDrag at the top of OnMouseButtonUp so they
	// reliably balance their BeginDrag regardless of how the mouse-up arrives.
	if (MouseDragType == DRAG_SETTING_RANGE && MouseDownPosition.IsSet())
	{
		// Zooming
		const FFrameTime MouseDownStart = ComputeFrameTimeFromMouse(InGeometry, MouseDownPosition.GetValue(), InRangeToScreen);

		const bool bCanZoomIn  = InMouseTime > MouseDownStart;
		const bool bCanZoomOut = ViewRangeStack.Num() > 0;
		if (bCanZoomIn || bCanZoomOut)
		{
			TRange<double> ViewRange = GetViewRange();
			if (!bCanZoomIn)
			{
				ViewRange = ViewRangeStack.Pop();
			}

			if (bCanZoomIn)
			{
				// push the current value onto the stack
				ViewRangeStack.Add(ViewRange);

				const FFrameRate TickResolution = GetTickResolution();
				ViewRange = TRange<double>(MouseDownStart.FrameNumber / TickResolution, InMouseTime.FrameNumber / TickResolution);
			}
			
			// Route through SetViewRange so a sub frame marquee cannot publish a degenerate view range
			SetViewRange(ViewRange.GetLowerBoundValue(), ViewRange.GetUpperBoundValue(), EViewRangeInterpolation::Immediate);
		}
	}
	else if (bMouseDownInRegion
		&& MouseDragType != DRAG_PLAYBACK_START
		&& MouseDragType != DRAG_PLAYBACK_END
		&& MouseDragType != DRAG_SELECTION_START
		&& MouseDragType != DRAG_SELECTION_END
		&& MouseDragType != DRAG_MARK
		&& MouseDragType != DRAG_MARK_START
		&& MouseDragType != DRAG_MARK_END
		&& MouseDragType != DRAG_SETTING_RANGE)
	{
		const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
		const bool bHandleMiddleMouseButton = InPointerEvent.GetEffectingButton() == EKeys::MiddleMouseButton && WidgetOwner.HasMouseCapture();

		// A press on a mark or mark range body is left for OnMouseMove to resolve, so a press released
		// without movement lands here. Treat it as a mark click, not an empty-slider click. The snapshot
		// is only meaningful for a genuine click. Any resolved drag (e.g. scrubbing) ends as that drag.
		// The marks can change while the button is held, so validate the index before using it.
		const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
		const int32 SnapshotMarkIndex = MouseDragType != DRAG_NONE
			? INDEX_NONE
			: MouseDownHoverMarkIndex == INDEX_NONE
				? MouseDownHoverMarkedFrameRangeIndex
				: MouseDownHoverMarkIndex;
		const int32 ClickedMarkIndex = MarkedFrames.IsValidIndex(SnapshotMarkIndex) ? SnapshotMarkIndex : INDEX_NONE;

		if (ClickedMarkIndex == INDEX_NONE)
		{
			FFrameTime ScrubTime = InMouseTime;

			if (MouseDragType == DRAG_SCRUBBING_TIME)
			{
				ScrubTime = ComputeScrubTimeFromMouse(InGeometry, InPointerEvent, InRangeToScreen);
			}
			else
			{
				const FVector2D PointerPosition  = InPointerEvent.GetScreenSpacePosition();
				ScrubTime = SnapTimeToNearestKey(InPointerEvent, InRangeToScreen, PointerPosition.X, ScrubTime);
			}

			ClearMarkSelection();

			// If middle mouse button down we don't evaluate on the time change
			CommitScrubPosition(ScrubTime, /*bIsScrubbing=*/false, /*bEvaluate*/!bHandleMiddleMouseButton);

			// Teleport the playhead to the clicked time.
			TimeSliderArgs.OnEndScrubberMovement.ExecuteIfBound();
		}
		else if (Sequencer.IsValid())
		{
			// Select or toggle the clicked mark or mark range, and optionally teleport the playhead to
			// the mark's start frame
			HandleDragMark_NoDragType(ClickedMarkIndex, /*bInForDragStart=*/false);

			const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
			const FModifierKeysState ModifierKeys = FSlateApplication::Get().GetModifierKeys();
			const bool bSnapPlayTimeToMark = ModifierKeys.AreModifersDown(EModifierKey::Shift);
			if (bSnapPlayTimeToMark || (SequencerSettings && SequencerSettings->GetSnapPlayTimeToPressedKey()))
			{
				// If middle mouse button down we don't evaluate on the time change
				CommitScrubPosition(MarkedFrames[ClickedMarkIndex].GetStartFrame(), /*bIsScrubbing=*/false, /*bEvaluate*/!bHandleMiddleMouseButton);
			}

			// A release onto a mark still ends the scrubber movement
			TimeSliderArgs.OnEndScrubberMovement.ExecuteIfBound();
		}
	}

	MouseDragType = DRAG_NONE;
	DragMarkedFrameIndex = INDEX_NONE;
	DragMarkedFrameStartFrames.Empty();
	bDragMarkCarriesKeySelection = false;
	DragMarkRangeKeys.Empty();
	DragMarkRangeSections.Empty();
	DistanceDragged = 0.f;
	ResetMouseInput();

	return FReply::Handled().ReleaseMouseCapture();
}

FReply FSequencerTimeSliderController::OnMouseButtonUp(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	const bool bHandleLeftMouseButton  = InPointerEvent.GetEffectingButton() == EKeys::LeftMouseButton  && OwnerWidget.HasMouseCapture();
	const bool bHandleRightMouseButton = InPointerEvent.GetEffectingButton() == EKeys::RightMouseButton && OwnerWidget.HasMouseCapture() && TimeSliderArgs.AllowZoom;
	const bool bHandleMiddleMouseButton = InPointerEvent.GetEffectingButton() == EKeys::MiddleMouseButton && OwnerWidget.HasMouseCapture();

	const FScrubRangeToScreen RangeToScreen = FScrubRangeToScreen(GetViewRange(), InGeometry.Size);
	const FFrameTime MouseTime = ComputeFrameTimeFromMouse(InGeometry, InPointerEvent.GetScreenSpacePosition(), RangeToScreen);

	// End any in-progress transactional drag up front. Catches two leak paths:
	//   - RMB up where OnMouseButtonUp_ContextMenu releases mouse capture before the
	//     LMB up reaches OnMouseButtonUp_MouseDragType
	//   - LMB up of a normal transactional drag, replacing the duplicate End-delegate
	//     cascade that used to live at the top of OnMouseButtonUp_MouseDragType
	// Idempotent: no-op when no transactional drag is in progress. See UE-381007.
	EndAnyInProgressTransactionalDrag();

	FReply OutReply = OnMouseButtonUp_ContextMenu(OwnerWidget, InGeometry, InPointerEvent);
	if (OutReply.IsEventHandled())
	{
		return OutReply;
	}

	if (bHandleLeftMouseButton || bHandleMiddleMouseButton)
	{
		OutReply = OnMouseButtonUp_MouseDragType(OwnerWidget, InGeometry, InPointerEvent, RangeToScreen, MouseTime);
		if (OutReply.IsEventHandled())
		{
			return OutReply;
		}
	}

	ResetMouseInput();

	return FReply::Unhandled();
}

FReply FSequencerTimeSliderController::OnMouseButtonDoubleClick(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	return OnMouseButtonDoubleClickImpl(OwnerWidget, InGeometry, InPointerEvent, /*bInFromTimeSlider=*/false);
}

FReply FSequencerTimeSliderController::OnTimeSliderMouseButtonDoubleClick(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	return OnMouseButtonDoubleClickImpl(OwnerWidget, InGeometry, InPointerEvent, /*bInFromTimeSlider=*/true);
}

bool FSequencerTimeSliderController::TryOpenMarkedFrameEditDialog(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent, const bool bInFromTimeSlider)
{
	using namespace UE::Sequencer::MarkedFrameContextMenu;

	// Locked marks take no hover or drag input. Ignore double-clicks on them too.
	if (InPointerEvent.GetEffectingButton() != EKeys::LeftMouseButton || TimeSliderArgs.AreMarkedFramesLocked.Get())
	{
		return false;
	}

	if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
	{
		FSequencerMarkedFrameContextMenu::FArgs MarkedFrameArgs;
		MarkedFrameArgs.WeakSequencer = Sequencer;
		MarkedFrameArgs.WeakTimeSliderController = AsShared();
		MarkedFrameArgs.Geometry = InGeometry;
		MarkedFrameArgs.PointerEvent = InPointerEvent;
		MarkedFrameArgs.bFromTimeSlider = bInFromTimeSlider;

		int32 HitMarkedFrameIndex = INDEX_NONE;
		if (FSequencerMarkedFrameContextMenu::SelectMarkedFrameAtMousePosition(MarkedFrameArgs, &HitMarkedFrameIndex))
		{
			// Double-clicking a mark or mark range opens its edit dialog
			UE::Sequencer::SMarkedFrameEdit::OpenDialog(Sequencer.ToSharedRef(), HitMarkedFrameIndex);
			return true;
		}
	}

	return false;
}

FReply FSequencerTimeSliderController::OnMouseButtonDoubleClickImpl(SWidget& WidgetOwner
	, const FGeometry& InGeometry
	, const FPointerEvent& InPointerEvent
	, const bool bInFromTimeSlider
	, const bool bInTryMarkEditDialog)
{
	// Settle a stale transactional drag, clearing the type directly would leak its transaction
	EndAnyInProgressTransactionalDrag();

	MouseDragType = DRAG_NONE;
	DragMarkedFrameIndex = INDEX_NONE;
	DragMarkedFrameStartFrames.Empty();
	bDragMarkCarriesKeySelection = false;
	DragMarkRangeKeys.Empty();
	DragMarkRangeSections.Empty();
	DistanceDragged = 0.f;

	if (bInTryMarkEditDialog && TryOpenMarkedFrameEditDialog(InGeometry, InPointerEvent, bInFromTimeSlider))
	{
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

void FSequencerTimeSliderController::OnMouseLeave(SWidget& OwnerWidget, const FPointerEvent& InPointerEvent)
{
	HoverMarkIndex = INDEX_NONE;
	HoverMarkedFrameRangeIndex = INDEX_NONE;
}

double FSequencerTimeSliderController::ComputeHeight() const
{
	using namespace UE::Sequencer;

	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (Sequencer.IsValid())
	{
		TViewModelPtr<IClockExtension> Clock = Sequencer->GetViewModel()->GetRootSequenceModel().ImplicitCast();
		if (Clock)
		{
			return Clock->GetDesiredTimeSliderHeight(Sequencer);
		}
	}
	return 22.0;
}

FReply FSequencerTimeSliderController::OnMouseMove(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	return OnMouseMoveImpl(OwnerWidget, InGeometry, InPointerEvent, false);
}

FReply FSequencerTimeSliderController::OnTimeSliderMouseMove(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	return OnMouseMoveImpl(OwnerWidget, InGeometry, InPointerEvent, true);
}

FReply FSequencerTimeSliderController::OnMouseMoveImpl(SWidget& WidgetOwner
	, const FGeometry& InGeometry
	, const FPointerEvent& InPointerEvent
	, const bool bInFromTimeSlider)
{
	// Cleared before any early out, a stale index would later hit an unrelated mark
	HoverMarkIndex = INDEX_NONE;
	HoverMarkedFrameRangeIndex = INDEX_NONE;

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return FReply::Unhandled();
	}

	USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return FReply::Unhandled();
	}

	const bool bHandleLeftMouseButton = InPointerEvent.IsMouseButtonDown(EKeys::LeftMouseButton);
	const bool bHandleRightMouseButton = InPointerEvent.IsMouseButtonDown(EKeys::RightMouseButton) && TimeSliderArgs.AllowZoom;
	const bool bHandleMiddleMouseButton = InPointerEvent.IsMouseButtonDown(EKeys::MiddleMouseButton);

	if (bHandleRightMouseButton)
	{
		OnMouseMove_RightMouseDown(InGeometry, InPointerEvent, *SequencerSettings);
	}
	else if ((bHandleLeftMouseButton || bHandleMiddleMouseButton) && MouseDownPosition.IsSet())
	{
		const TRange<double> LocalViewRange = GetViewRange();
		const FScrubRangeToScreen RangeToScreen(LocalViewRange, InGeometry.Size);
		OnMouseMove_LeftAndMiddleMouseDown(InGeometry, InPointerEvent, bInFromTimeSlider, RangeToScreen, *SequencerSettings);
	}
	else if (bInFromTimeSlider)
	{
		UpdateMarkedFrameHover(InGeometry, InPointerEvent);
	}

	if (DistanceDragged != 0.f && (bHandleLeftMouseButton || bHandleRightMouseButton))
	{
		// Re-capturing releases first, which Slate reports to the widget as a capture loss
		return WidgetOwner.HasMouseCapture() ? FReply::Handled() : FReply::Handled().CaptureMouse(WidgetOwner.AsShared());
	}

	return FReply::Handled();
}

void FSequencerTimeSliderController::UpdateMarkedFrameHover(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent, const bool bInIgnoreRangeHandles)
{
	HoverMarkIndex = INDEX_NONE;
	HoverMarkedFrameRangeIndex = INDEX_NONE;

	if (TimeSliderArgs.AreMarkedFramesLocked.Get())
	{
		return;
	}

	const TRange<double> LocalViewRange = GetViewRange();
	const FScrubRangeToScreen MarkedFrameRangeToScreen(LocalViewRange, InGeometry.Size);
	const FVector2D MarkedFrameLocalMousePosition = InGeometry.AbsoluteToLocal(InPointerEvent.GetScreenSpacePosition());

	// The selection and playback range handles take the drag at their frame, so nothing marked hovers
	// there either, otherwise the highlight would promise a mark drag the press does not start. A middle
	// press is the exception, the handles never take it, so its hover and click snapshot keep the mark.
	if (!bInIgnoreRangeHandles && HitTestRangeHandles(MarkedFrameRangeToScreen, MarkedFrameLocalMousePosition.X))
	{
		return;
	}

	const FMarkedFrameHitTestContext MarkedFrameContext(*this);

	// A single mark draws on top of a range body and of a range's edges, so it wins the hover and the
	// click over both. Range hits (line or label) resolve as the body below.
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MarkedFrameContext.MarkedFrames;
	int32 HitMarkIndex = INDEX_NONE;
	const bool bHitMark = HitTestMark(InGeometry, MarkedFrameRangeToScreen, MarkedFrameLocalMousePosition.X, /*bInTestLabelBox=*/true, MarkedFrameContext, &HitMarkIndex, nullptr, MarkedFrameLocalMousePosition.Y);
	if (bHitMark && !MarkedFrames[HitMarkIndex].IsRange())
	{
		HoverMarkIndex = HitMarkIndex;
		return;
	}

	if (HitTestMarkedFrameRangeEitherEdge(InGeometry, MarkedFrameRangeToScreen, MarkedFrameLocalMousePosition.X, MarkedFrameContext, &HoverMarkedFrameRangeIndex, nullptr, /*bInIncludeTimelineArea=*/true, MarkedFrameLocalMousePosition.Y))
	{
		return;
	}

	if (!HitTestMarkedFrameRange(InGeometry, MarkedFrameRangeToScreen, MarkedFrameLocalMousePosition, MarkedFrameContext, &HoverMarkedFrameRangeIndex) && bHitMark)
	{
		// A range's line or label with no body under the cursor
		HoverMarkIndex = HitMarkIndex;
	}
}

FReply FSequencerTimeSliderController::OnMouseMove_LeftAndMiddleMouseDown(const FGeometry& InGeometry
	, const FPointerEvent& InPointerEvent
	, const bool bInFromTimeSlider
	, const FScrubRangeToScreen& InRangeToScreen
	, const USequencerSettings& InSequencerSettings)
{
	const bool bHandleLeftMouseButton = InPointerEvent.IsMouseButtonDown(EKeys::LeftMouseButton);
	const bool bHandleRightMouseButton = InPointerEvent.IsMouseButtonDown(EKeys::RightMouseButton) && TimeSliderArgs.AllowZoom;
	const bool bHandleMiddleMouseButton = InPointerEvent.IsMouseButtonDown(EKeys::MiddleMouseButton);

	DistanceDragged += FMath::Abs(InPointerEvent.GetCursorDelta().X);

	// 1) Determine the drag mode once the drag threshold has been crossed
	if (MouseDragType == DRAG_NONE
		&& DistanceDragged > 0.f/*FSlateApplication::Get().GetDragTriggerDistance()*/
		&& (bHandleLeftMouseButton || bHandleMiddleMouseButton)
		&& UE::CurveEditor::InputState::IsScrubTimeCommandPressed(FSequencerCommands::Get().ScrubTimeViewport))
	{
		MouseDragType = DRAG_SCRUBBING_TIME;
		TimeSliderArgs.OnBeginScrubberMovement.ExecuteIfBound();
	}

	if (MouseDragType == DRAG_NONE
		&& DistanceDragged > 0.f/*FSlateApplication::Get().GetDragTriggerDistance()*/)
	{
		const FFrameTime MouseDownFree = ComputeFrameTimeFromMouse(InGeometry
			, MouseDownPosition.GetValue(), InRangeToScreen, false);

		const FFrameRate TickResolution = GetTickResolution();
		const bool bLockedPlayRange = TimeSliderArgs.IsPlaybackRangeLocked.Get();
		const float MouseDownPixel = InRangeToScreen.InputToLocalX(MouseDownFree / TickResolution);
		const bool bHitScrubber = GetHitTestScrubPixelMetrics(InRangeToScreen).HandleRangePx.Contains(MouseDownPixel);
		const bool bCanStartDrag = !bHandleMiddleMouseButton && !bHitScrubber;
		const bool bCanStartMarkedFrameDrag = bCanStartDrag && !TimeSliderArgs.AreMarkedFramesLocked.Get();
		// Mark range bodies are only grabbable in the time slider band. Mark and mark range start/end
		// lines draw full-height in the track area and stay draggable from there too.
		const bool bCanStartMarkedFrameRangeDrag = bCanStartMarkedFrameDrag && bInFromTimeSlider;

		const TRange<double> SelectionRange = TimeSliderArgs.SelectionRange.Get() / TickResolution;
		const TRange<double> PlaybackRange = TimeSliderArgs.PlaybackRange.Get() / TickResolution;

		const FVector2D MarkedFrameMouseDownLocalPosition = InGeometry.AbsoluteToLocal(MouseDownPosition.GetValue());
		const TOptional<float> MarkHitPixelY = bInFromTimeSlider ? TOptional<float>(MarkedFrameMouseDownLocalPosition.Y) : TOptional<float>();
		int32 HitMarkIndex = INDEX_NONE;
		const FMarkedFrameHitTestContext MarkedFrameContext(*this);

		// Among the mark targets a single mark draws on top of a range body and of a range's edges, so it
		// wins the grab over both. Range hits (line or label) resolve after the edges, before the body.
		int32 HitTestMarkIndex = INDEX_NONE;
		const bool bHitTestMarkHit = bCanStartMarkedFrameDrag
			&& HitTestMark(InGeometry
				, InRangeToScreen
				, MarkedFrameMouseDownLocalPosition.X
				, /*bInTestLabelBox=*/bInFromTimeSlider
				, MarkedFrameContext
				, &HitTestMarkIndex
				, nullptr
				, MarkHitPixelY);
		const bool bHitSingleMark = bHitTestMarkHit && !MarkedFrameContext.MarkedFrames[HitTestMarkIndex].IsRange();

		bool bIsStartEdge = false;

		// The selection and playback range handles keep their frame on a left press, as they did before
		// mark ranges existed, so a mark or a mark range edge there yields to the handle. With Sync Selection
		// Range To Mark Range on, the selection range matches the mark range, so neither of its edges can
		// be resized from the band until that option is off. See
		// FToolableTimeSliderController::ResolveDragTarget, which orders its drag resolution the same way.
		// Disable selection range test if it's empty so that the playback range scrubbing gets priority
		if (bCanStartDrag
			&& !SelectionRange.IsEmpty()
			&& HitTestRangeEnd(InRangeToScreen, SelectionRange, MouseDownPixel))
		{
			// selection range end scrubber
			MouseDragType = DRAG_SELECTION_END;
			TimeSliderArgs.OnSelectionRangeBeginDrag.ExecuteIfBound();
		}
		else if (bCanStartDrag
			&& !SelectionRange.IsEmpty()
			&& HitTestRangeStart(InRangeToScreen, SelectionRange, MouseDownPixel))
		{
			// selection range start scrubber
			MouseDragType = DRAG_SELECTION_START;
			TimeSliderArgs.OnSelectionRangeBeginDrag.ExecuteIfBound();
		}
		else if (bCanStartDrag
			&& !bLockedPlayRange
			&& HitTestRangeEnd(InRangeToScreen, PlaybackRange, MouseDownPixel))
		{
			// playback range end scrubber
			MouseDragType = DRAG_PLAYBACK_END;
			TimeSliderArgs.OnPlaybackRangeBeginDrag.ExecuteIfBound();
		}
		else if (bCanStartDrag
			&& !bLockedPlayRange
			&& HitTestRangeStart(InRangeToScreen, PlaybackRange, MouseDownPixel))
		{
			// playback range start scrubber
			MouseDragType = DRAG_PLAYBACK_START;
			TimeSliderArgs.OnPlaybackRangeBeginDrag.ExecuteIfBound();
		}
		else if (!bHitSingleMark
			&& bCanStartMarkedFrameDrag
			&& HitTestMarkedFrameRangeEitherEdge(InGeometry, InRangeToScreen, MarkedFrameMouseDownLocalPosition.X, MarkedFrameContext, &HitMarkIndex, &bIsStartEdge, /*bInIncludeTimelineArea=*/true, MarkHitPixelY))
		{
			MouseDragType = bIsStartEdge ? DRAG_MARK_START : DRAG_MARK_END;
			DragMarkedFrameIndex = HitMarkIndex;
			const FMovieSceneMarkedFrame& HitMarkedFrame = MarkedFrameContext.MarkedFrames[HitMarkIndex];
			DragMarkedFrameBounds = TRange<FFrameNumber>(HitMarkedFrame.GetStartFrame(), HitMarkedFrame.GetEndFrame());

			HandleDragMark_NoDragType(HitMarkIndex, /*bInForDragStart=*/true);

			TimeSliderArgs.OnMarkBeginDrag.ExecuteIfBound();
		}
		else if (bHitTestMarkHit)
		{
			MouseDragType = DRAG_MARK;
			DragMarkedFrameIndex = HitTestMarkIndex;
			bDragMarkMovesRangeContents = false;

			ResetPendingMarkDrag();

			HandleDragMark_NoDragType(HitTestMarkIndex, /*bInForDragStart=*/true);

			// Alt (with no other modifier) also drags every mark that starts on the same frame.
			// Runs after the selection handling above so its pre-select cannot make that grab read as
			// a grab of an already selected mark.
			if (InPointerEvent.IsAltDown() && !InPointerEvent.IsControlDown() && !InPointerEvent.IsShiftDown())
			{
				SelectMarksAtSameStartFrame(HitTestMarkIndex);
			}

			CaptureDragMarkedFrameStartFrames();

			TimeSliderArgs.OnMarkBeginDrag.ExecuteIfBound();
		}
		// Drag anywhere on a mark range body moves it. This must precede DRAG_SETTING_RANGE so the mark
		// range drag wins over the Control-drag view-range marquee.
		else if (bCanStartMarkedFrameRangeDrag
			&& HitTestMarkedFrameRange(InGeometry, InRangeToScreen, MarkedFrameMouseDownLocalPosition, MarkedFrameContext, &HitMarkIndex))
		{
			MouseDragType = DRAG_MARK;
			DragMarkedFrameIndex = HitMarkIndex;

			ResetPendingMarkDrag();

			HandleDragMark_NoDragType(HitMarkIndex, /*bInForDragStart=*/true);

			bDragMarkMovesRangeContents = InPointerEvent.IsShiftDown();

			CaptureDragMarkedFrameStartFrames();

			TimeSliderArgs.OnMarkBeginDrag.ExecuteIfBound();

			// Shift also carries the range's contents. Capture the keys and sections inside the range so
			// HandleDragMark moves them along with the mark, matching the toolable timeline.
			if (bDragMarkMovesRangeContents)
			{
				CaptureMarkRangeContents(HitMarkIndex);
			}
		}
		else if (FSlateApplication::Get().GetModifierKeys().AreModifersDown(EModifierKey::Control) && bHandleMiddleMouseButton == false)
		{
			MouseDragType = DRAG_SETTING_RANGE;
		}
		else if (bMouseDownInRegion)
		{
			MouseDragType = DRAG_SCRUBBING_TIME;
			TimeSliderArgs.OnBeginScrubberMovement.ExecuteIfBound();
		}
	}

	// 2) Do the drag update in the same mouse-move event after MouseDragType is chosen
	if (MouseDragType != DRAG_NONE)
	{
		const FVector2D ReportedMousePosition = InPointerEvent.GetScreenSpacePosition();
		const FVector2D PreviousMousePosition = LastMousePosition.Get(ReportedMousePosition);
		const FVector2D CursorDelta = InPointerEvent.GetCursorDelta();

		FVector2D CurrentMousePosition = ReportedMousePosition;
		if (!CursorDelta.IsNearlyZero()
			&& (ReportedMousePosition - PreviousMousePosition).IsNearlyZero())
		{
			CurrentMousePosition = PreviousMousePosition + CursorDelta;
		}

		const FFrameTime MouseEndTime = ComputeFrameTimeFromMouse(InGeometry, CurrentMousePosition, InRangeToScreen);
		const FFrameTime MouseStartTime = ComputeFrameTimeFromMouse(InGeometry, MouseDownPosition.GetValue(), InRangeToScreen);
		const FFrameNumber DiffFrame = MouseEndTime.FrameNumber - MouseStartTime.FrameNumber;

		// Set the start playback range time?
		if (MouseDragType == DRAG_PLAYBACK_START)
		{
			if (InPointerEvent.IsShiftDown())
			{
				SetPlaybackRangeStart(MouseDownPlaybackRange.GetLowerBoundValue() + DiffFrame);
				SetPlaybackRangeEnd(MouseDownPlaybackRange.GetUpperBoundValue() + DiffFrame);
			}
			else
			{
				SetPlaybackRangeStart(MouseEndTime.FrameNumber);
			}
		}
		// Set the end playback range time?
		else if (MouseDragType == DRAG_PLAYBACK_END)
		{
			if (InPointerEvent.IsShiftDown())
			{
				SetPlaybackRangeStart(MouseDownPlaybackRange.GetLowerBoundValue() + DiffFrame);
				SetPlaybackRangeEnd(MouseDownPlaybackRange.GetUpperBoundValue() + DiffFrame);
			}
			else
			{		
				SetPlaybackRangeEnd(MouseEndTime.FrameNumber);
			}
		}
		// Set the start selection range time?
		else if (MouseDragType == DRAG_SELECTION_START)
		{
			if (InPointerEvent.IsShiftDown())
			{
				SetSelectionRangeStart(MouseDownSelectionRange.GetLowerBoundValue() + DiffFrame);
				SetSelectionRangeEnd(MouseDownSelectionRange.GetUpperBoundValue() + DiffFrame);
			}
			else
			{
				SetSelectionRangeStart(MouseEndTime.FrameNumber);
			}
		}
		// Set the end selection range time?
		else if (MouseDragType == DRAG_SELECTION_END)
		{
			if (InPointerEvent.IsShiftDown())
			{
				SetSelectionRangeStart(MouseDownSelectionRange.GetLowerBoundValue() + DiffFrame);
				SetSelectionRangeEnd(MouseDownSelectionRange.GetUpperBoundValue() + DiffFrame);
			}
			else 
			{
				SetSelectionRangeEnd(MouseEndTime.FrameNumber);
			}
		}
		else if (MouseDragType == DRAG_MARK)
		{
			const FFrameTime LastMouseTime = ComputeFrameTimeFromMouse(InGeometry, PreviousMousePosition, InRangeToScreen);
			const FFrameNumber LastDiffFrame = MouseEndTime.FrameNumber - LastMouseTime.FrameNumber;
			HandleDragMark(LastDiffFrame);
		}
		else if (MouseDragType == DRAG_MARK_START || MouseDragType == DRAG_MARK_END)
		{
			// The toolable timeline enters the edge drag states at press time, so a vertical-only move
			// arrives here with no horizontal motion. Skip the update or the edge snaps to the pixel
			// under the press and a release that resolves as a click silently commits the moved edge.
			if (DistanceDragged > 0.f)
			{
				HandleDragMarkRangeEdge(DragMarkedFrameIndex, MouseEndTime.FrameNumber, MouseDragType == DRAG_MARK_START);
			}
		}
		else if (MouseDragType == DRAG_SCRUBBING_TIME)
		{
			const FFrameTime ScrubTime = ComputeScrubTimeFromMouse(InGeometry, InPointerEvent, InRangeToScreen);
			// Delegate responsibility for clamping to the current view range to the client.
			// If middle mouse button down we don't evaluate on the time change.
			CommitScrubPosition(ScrubTime, /*bIsScrubbing=*/true, /*bEvaluate=*/!bHandleMiddleMouseButton);
		}

		LastMousePosition = CurrentMousePosition;
	}

	return FReply::Unhandled();
}

FReply FSequencerTimeSliderController::OnMouseMove_RightMouseDown(const FGeometry& InGeometry
	, const FPointerEvent& InPointerEvent
	, const USequencerSettings& InSequencerSettings)
{
	DistanceDragged += FMath::Abs(InPointerEvent.GetCursorDelta().X);

	if (!bPanning)
	{
		if (DistanceDragged > 0.f/*FSlateApplication::Get().GetDragTriggerDistance()*/)
		{
			bPanning = true;
		}
	}
	else if (InPointerEvent.IsShiftDown() && InPointerEvent.IsAltDown())
	{
		const FVector2D PointerPosition = InPointerEvent.GetScreenSpacePosition();
		const FFrameRate TickResolution = GetTickResolution();

		float MouseFractionX = InGeometry.AbsoluteToLocal(PointerPosition).X / InGeometry.GetLocalSize().X;

		// If zooming on the current time, adjust mouse fractionX
		if (InSequencerSettings.GetZoomPosition() == ESequencerZoomPosition::SZP_CurrentTime)
		{
			const double ScrubPosition = TimeSliderArgs.ScrubPosition.Get() / TickResolution;
			if (GetViewRange().Contains(ScrubPosition))
			{
				FScrubRangeToScreen RangeToScreen(GetViewRange(), InGeometry.Size);
				const float TimePosition = RangeToScreen.InputToLocalX(ScrubPosition);
				MouseFractionX = TimePosition / InGeometry.GetLocalSize().X;
			}
		}

		const float ZoomDelta = -0.01f * InPointerEvent.GetCursorDelta().X;
		ZoomByDelta(ZoomDelta, MouseFractionX);
	}
	else
	{
		const TRange<double> LocalViewRange = GetViewRange();
		const double LocalViewRangeMin = LocalViewRange.GetLowerBoundValue();
		const double LocalViewRangeMax = LocalViewRange.GetUpperBoundValue();

		const FScrubRangeToScreen ScaleInfo(LocalViewRange, InGeometry.Size);
		const FVector2D ScreenDelta = InPointerEvent.GetCursorDelta();
		const FVector2D InputDelta = FVector2D(ScreenDelta.X / ScaleInfo.PixelsPerInput, 0.);

		double NewViewOutputMin = LocalViewRangeMin - InputDelta.X;
		double NewViewOutputMax = LocalViewRangeMax - InputDelta.X;

		ClampViewRange(NewViewOutputMin, NewViewOutputMax);
		SetViewRange(NewViewOutputMin, NewViewOutputMax, EViewRangeInterpolation::Immediate);
	}

	return FReply::Handled();
}

void FSequencerTimeSliderController::CommitScrubPosition( FFrameTime NewValue, bool bIsScrubbing, bool bEvaluate)
{
	using namespace UE::Sequencer;

	bIsEvaluating = bEvaluate;

	// The user can scrub past the viewing range of the time slider controller, so we clamp it to the view range.
	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if(!Sequencer.IsValid())
	{
		return;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	const bool bIsWarped = SequencerSettings && SequencerSettings->GetTimeWarpDisplayMode() == ESequencerTimeWarpDisplay::WarpedTime;
	FTimeDomainOverride TimeDomainOverride = Sequencer->OverrideTimeDomain(bIsWarped ? ETimeDomain::Warped : ETimeDomain::Unwarped);

	Sequencer->SnapSequencerTime(NewValue);

	if (bIsScrubbing)
	{
		FAnimatedRange ViewRange = GetViewRange();
	
		FFrameRate DisplayRate = Sequencer->GetFocusedDisplayRate();
		FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();

		FFrameTime LowerBound = (ViewRange.GetLowerBoundValue() * TickResolution).CeilToFrame();
		FFrameTime UpperBound = (ViewRange.GetUpperBoundValue() * TickResolution).FloorToFrame();

		if (SequencerSettings && SequencerSettings->GetForceWholeFrames())
		{
			LowerBound = FFrameRate::Snap(LowerBound, TickResolution, DisplayRate);
			UpperBound = FFrameRate::Snap(UpperBound, TickResolution, DisplayRate);
		}

		NewValue = FMath::Clamp(NewValue, LowerBound, UpperBound);
	}

	// Manage the scrub position ourselves if its not bound to a delegate
	if ( !TimeSliderArgs.ScrubPosition.IsBound() )
	{
		TimeSliderArgs.ScrubPosition.Set( NewValue );
	}

	TimeSliderArgs.OnScrubPositionChanged.ExecuteIfBound( NewValue, bIsScrubbing, bEvaluate);
}

FReply FSequencerTimeSliderController::OnMouseWheel(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	if (TimeSliderArgs.AllowZoom && InPointerEvent.IsControlDown())
	{
		float MouseFractionX = InGeometry.AbsoluteToLocal(InPointerEvent.GetScreenSpacePosition()).X / InGeometry.GetLocalSize().X;

		// If zooming on the current time, adjust mouse fractionX
		const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
		const USequencerSettings* SequencerSettings = nullptr;
		if (Sequencer.IsValid())
		{
			SequencerSettings = Sequencer->GetSequencerSettings();
		}

		if (SequencerSettings && SequencerSettings->GetZoomPosition() == ESequencerZoomPosition::SZP_CurrentTime)
		{
			const double ScrubPosition = TimeSliderArgs.ScrubPosition.Get() / GetTickResolution();
			if (GetViewRange().Contains(ScrubPosition))
			{
				FScrubRangeToScreen RangeToScreen(GetViewRange(), InGeometry.Size);
				float TimePosition = RangeToScreen.InputToLocalX(ScrubPosition);
				MouseFractionX = TimePosition / InGeometry.GetLocalSize().X;
			}
		}

		const float ZoomDelta = -0.2f * InPointerEvent.GetWheelDelta();
		if (ZoomByDelta(ZoomDelta, MouseFractionX))
		{
			return FReply::Handled();
		}
	}
	else if (InPointerEvent.IsShiftDown())
	{
		PanByDelta(-InPointerEvent.GetWheelDelta());
		return FReply::Handled();
	}
	
	return FReply::Unhandled();
}

FCursorReply FSequencerTimeSliderController::OnCursorQuery( const SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& CursorEvent ) const
{
	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return FCursorReply::Unhandled();
	}

	const FAnimatedRange ViewRange = GetViewRange();
	const FScrubRangeToScreen RangeToScreen(ViewRange, MyGeometry.Size);

	const FFrameRate TickResolution   = GetTickResolution();
	const bool       bLockedPlayRange = TimeSliderArgs.IsPlaybackRangeLocked.Get();
	const bool       bLockedMarkedFrames = TimeSliderArgs.AreMarkedFramesLocked.Get();
	const FVector2D  LocalMousePosition = MyGeometry.AbsoluteToLocal(CursorEvent.GetScreenSpacePosition());
	const float      HitTestPixel     = LocalMousePosition.X;
	const bool       bHitScrubber     = GetHitTestScrubPixelMetrics(RangeToScreen).HandleRangePx.Contains(HitTestPixel);

	TRange<double>   SelectionRange   = TimeSliderArgs.SelectionRange.Get() / TickResolution;
	TRange<double>   PlaybackRange    = TimeSliderArgs.PlaybackRange.Get()  / TickResolution;

	if (MouseDragType == DRAG_SCRUBBING_TIME
		|| UE::CurveEditor::InputState::IsScrubTimeCommandPressed(FSequencerCommands::Get().ScrubTimeViewport))
	{
		return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	}

	// Use L/R resize cursor if we're dragging or hovering a playback range bound
	if ((MouseDragType == DRAG_PLAYBACK_END) ||
		(MouseDragType == DRAG_PLAYBACK_START) ||
		(MouseDragType == DRAG_SELECTION_START) ||
		(MouseDragType == DRAG_SELECTION_END) ||
		(!bLockedPlayRange         && !bHitScrubber && HitTestRangeStart(RangeToScreen, PlaybackRange,  HitTestPixel)) ||
		(!bLockedPlayRange         && !bHitScrubber && HitTestRangeEnd(  RangeToScreen, PlaybackRange,  HitTestPixel)) ||
		(!SelectionRange.IsEmpty() && !bHitScrubber && HitTestRangeStart(RangeToScreen, SelectionRange, HitTestPixel)) ||
		(!SelectionRange.IsEmpty() && !bHitScrubber && HitTestRangeEnd(  RangeToScreen, SelectionRange, HitTestPixel)))
	{
		return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	}

	// A range's edges resize with a plain drag and show the resize cursor. Any other mark hit
	// moves whole and shows the move cursor.
	if (MouseDragType == DRAG_MARK_START
		|| MouseDragType == DRAG_MARK_END)
	{
		return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	}

	if (MouseDragType == DRAG_MARK)
	{
		return FCursorReply::Cursor(EMouseCursor::CardinalCross);
	}

	if (!bLockedMarkedFrames && !bHitScrubber)
	{
		const FMarkedFrameHitTestContext MarkedFrameContext(*this);

		// A single mark draws on top of a range body and of a range's edges, so it keeps its move cursor
		// over both. Range hits (line or label) resolve after the edges, as the body does.
		int32 HitMarkIndex = INDEX_NONE;
		const bool bHitMark = HitTestMark(MyGeometry, RangeToScreen, LocalMousePosition.X, /*bInTestLabelBox=*/true, MarkedFrameContext, &HitMarkIndex, nullptr, LocalMousePosition.Y);
		if (bHitMark && !MarkedFrameContext.MarkedFrames[HitMarkIndex].IsRange())
		{
			return FCursorReply::Cursor(EMouseCursor::CardinalCross);
		}

		if (HitTestMarkedFrameRangeEitherEdge(MyGeometry, RangeToScreen, LocalMousePosition.X, MarkedFrameContext, nullptr, nullptr, /*bInIncludeTimelineArea=*/true, LocalMousePosition.Y))
		{
			return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
		}

		if (bHitMark)
		{
			return FCursorReply::Cursor(EMouseCursor::CardinalCross);
		}

		if (HitTestMarkedFrameRange(MyGeometry, RangeToScreen, LocalMousePosition, MarkedFrameContext))
		{
			return FCursorReply::Cursor(EMouseCursor::CardinalCross);
		}
	}

	return FCursorReply::Unhandled();
}

int32 FSequencerTimeSliderController::OnPaintViewArea( const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, bool bEnabled, const FPaintViewAreaArgs& Args ) const
{
	using namespace UE::MovieScene;
	using namespace UE::Sequencer;

	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return LayerId;
	}

	const ESlateDrawEffect DrawEffects = bEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;

	TRange<double> LocalViewRange = GetViewRange();
	FScrubRangeToScreen RangeToScreen( LocalViewRange, AllottedGeometry.Size );

	if (Args.PlaybackRangeArgs.IsSet())
	{
		FPaintPlaybackRangeArgs PaintArgs = Args.PlaybackRangeArgs.GetValue();
		LayerId = DrawPlaybackRange(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, PaintArgs);
		LayerId = DrawSubSequenceRange(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, PaintArgs);
		PaintArgs.SolidFillOpacity = 0.f;
		LayerId = DrawSelectionRange(AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, RangeToScreen, PaintArgs);
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();

	if( Args.bDisplayTickLines )
	{
		static FLinearColor TickColor(0.f, 0.f, 0.f, 0.3f);

		// Draw major tick lines in the section area
		FDrawTickArgs DrawTickArgs;
		{
			DrawTickArgs.AllottedGeometry = AllottedGeometry;
			DrawTickArgs.bMirrorLabels = false;
			DrawTickArgs.bOnlyDrawMajorTicks = true;
			DrawTickArgs.TickColor = TickColor;
			DrawTickArgs.CullingRect = MyCullingRect;
			DrawTickArgs.DrawEffects = DrawEffects;
			// Draw major ticks under sections
			DrawTickArgs.StartLayer = LayerId-1;
			// Draw the tick the entire height of the section area
			DrawTickArgs.TickOffset = 0.0f;
			DrawTickArgs.MajorTickHeight = AllottedGeometry.Size.Y;
		}

		DrawTicks( OutDrawElements, LocalViewRange, RangeToScreen, DrawTickArgs );

		if (SequencerSettings && SequencerSettings->ShouldDrawHorizontalTrackSeparatorLines())
		{
			DrawHorizontalTrackSeparatorLines(OutDrawElements, DrawTickArgs);
		}
	}

	if (Args.bDisplayMarkedFrames)
	{
		LayerId = DrawMarkedFrames(AllottedGeometry, RangeToScreen, OutDrawElements, LayerId, DrawEffects, false);
	}

	LayerId = DrawScalingAnchors(AllottedGeometry, RangeToScreen, OutDrawElements, LayerId, DrawEffects);

	LayerId = DrawVerticalFrames(AllottedGeometry, RangeToScreen, OutDrawElements, LayerId, DrawEffects);

	const FTimeWarpTrackModel* ActiveTimeWarpTrack = nullptr;
	const TViewModelPtr<FSequenceModel> RootSequenceModel = Sequencer->GetViewModel()->GetRootSequenceModel();
	if (RootSequenceModel.IsValid())
	{
		const TSharedPtr<FSharedViewModelData> RootSharedData = RootSequenceModel->GetSharedData();
		if (RootSharedData.IsValid())
		{
			FTimeWarpTrackExtension* const TimeWarpExtension = RootSharedData->CastDynamic<FTimeWarpTrackExtension>();
			if (TimeWarpExtension)
			{
				ActiveTimeWarpTrack = TimeWarpExtension->GetActiveTimeWarpTrack();
			}
		}
	}

	FLinearColor TimeWarpColor = FStyleColors::AccentOrange.GetSpecifiedColor();

	// If we have no active timewarp track, just draw the single scrub position
	if (ActiveTimeWarpTrack == nullptr || !SequencerSettings || SequencerSettings->GetTimeWarpDisplayMode() != ESequencerTimeWarpDisplay::Both)
	{
		const bool bIsWarped = (SequencerSettings && SequencerSettings->GetTimeWarpDisplayMode() == ESequencerTimeWarpDisplay::WarpedTime && ActiveTimeWarpTrack != nullptr);
		FLinearColor ScrubColor = bIsWarped ? TimeWarpColor : FLinearColor::White;

		FQualifiedFrameTime ScrubPosition = FQualifiedFrameTime(TimeSliderArgs.ScrubPosition.Get(), GetTickResolution());
		FScrubberMetrics    ScrubMetrics  = GetScrubPixelMetrics(ScrubPosition, RangeToScreen);

		if (ScrubMetrics.bDrawExtents)
		{
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId + 1,
				AllottedGeometry.ToPaintGeometry(
					FVector2f(ScrubMetrics.FrameExtentsPx.Size<float>(), AllottedGeometry.Size.Y),
					FSlateLayoutTransform(FVector2f(ScrubMetrics.FrameExtentsPx.GetLowerBoundValue(), 0.f))),
				ScrubFillBrush,
				DrawEffects,
				ScrubColor.CopyWithNewOpacity(0.5f)
			);
		}

		if (Args.bDisplayScrubPosition)
		{
			const float ScrubPixelX = RangeToScreen.InputToLocalX(ScrubPosition.AsSeconds());

			TArray<FVector2f> LinePoints;
			LinePoints.AddUninitialized(2);
			LinePoints[0] = FVector2f( ScrubPixelX, 0.f );
			LinePoints[1] = FVector2f( ScrubPixelX, AllottedGeometry.Size.Y );

			// Draw a white line for the unwarped scrub position
			FSlateDrawElement::MakeLines(
				OutDrawElements,
				LayerId+1,
				AllottedGeometry.ToPaintGeometry(),
				LinePoints,
				DrawEffects,
				ScrubColor,
				false
			);
		}
	}
	else
	{
		// Handle timewarp by drawing the white (unwarped) position up to the bottom of the active timewarp track,
		//     then draw the orange (warped) time from there
		FVirtualGeometry Geometry = ActiveTimeWarpTrack->GetVirtualGeometry();
		const float UnwarpedScrubVerticalClip = Sequencer->GetUnderlyingSequencerWidget()->GetPinnedTreeView()->VirtualToPhysical(Geometry.GetTop() + Geometry.GetNestedHeight());

		FQualifiedFrameTime UnwarpedScrubPosition = Sequencer->GetUnwarpedLocalTime();

		FQualifiedFrameTime WarpedScrubPosition   = Sequencer->GetLocalTime();
		FScrubberMetrics    UnwarpedScrubMetrics  = GetScrubPixelMetrics(UnwarpedScrubPosition, RangeToScreen);
		FScrubberMetrics    WarpedScrubMetrics    = GetScrubPixelMetrics(WarpedScrubPosition, RangeToScreen);

		if (UnwarpedScrubMetrics.bDrawExtents)
		{
			// Draw a box for the unwarped scrub position
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId+1,
				AllottedGeometry.ToPaintGeometry(
					FVector2f(UnwarpedScrubMetrics.FrameExtentsPx.Size<float>(), UnwarpedScrubVerticalClip - 1.f),
					FSlateLayoutTransform(FVector2f(UnwarpedScrubMetrics.FrameExtentsPx.GetLowerBoundValue(), 0.f))),
				ScrubFillBrush,
				DrawEffects,
				FLinearColor::White.CopyWithNewOpacity(0.5f)
			);

			// Draw a box for the warped scrub position
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId + 1,
				AllottedGeometry.ToPaintGeometry(
					FVector2f(WarpedScrubMetrics.FrameExtentsPx.Size<float>(), AllottedGeometry.Size.Y - UnwarpedScrubVerticalClip),
					FSlateLayoutTransform(FVector2f(WarpedScrubMetrics.FrameExtentsPx.GetLowerBoundValue(), UnwarpedScrubVerticalClip))),
				ScrubFillBrush,
				DrawEffects,
				TimeWarpColor.CopyWithNewOpacity(0.75f)
			);
		}

		if (Args.bDisplayScrubPosition)
		{
			const float UnwarpedScrubPixelX = RangeToScreen.InputToLocalX(UnwarpedScrubPosition.AsSeconds());
			const float WarpedScrubPixelX   = RangeToScreen.InputToLocalX(WarpedScrubPosition.AsSeconds());
			const float OriginPixelX        = RangeToScreen.InputToLocalX(0.f);

			TArray<FVector2f> LinePoints;
			LinePoints.AddUninitialized(2);
			LinePoints[0] = FVector2f( UnwarpedScrubPixelX, 0.f );
			LinePoints[1] = FVector2f( UnwarpedScrubPixelX, UnwarpedScrubVerticalClip-1.f );

			// Draw a white line for the unwarped scrub position
			FSlateDrawElement::MakeLines(
				OutDrawElements,
				LayerId+1,
				AllottedGeometry.ToPaintGeometry(),
				LinePoints,
				DrawEffects,
				FLinearColor(1.f, 1.f, 1.f, .5f),
				false
			);

			LinePoints[0] = FVector2f( WarpedScrubPixelX, UnwarpedScrubVerticalClip );
			LinePoints[1] = FVector2f( WarpedScrubPixelX, AllottedGeometry.Size.Y );

			// Draw a line for the warped scrub position
			FSlateDrawElement::MakeLines(
				OutDrawElements,
				LayerId+1,
				AllottedGeometry.ToPaintGeometry(),
				LinePoints,
				DrawEffects,
				TimeWarpColor,
				false
			);

			// Optional cvar for drawing the dashed line
			if (GSequencerShowTimeWarpScrubberLink)
			{
				const float StartLine = WarpedScrubPixelX < UnwarpedScrubPixelX ? WarpedScrubPixelX : UnwarpedScrubPixelX;
				const float EndLine   = WarpedScrubPixelX < UnwarpedScrubPixelX ? UnwarpedScrubPixelX : WarpedScrubPixelX;

				const float HalfPos = (EndLine + StartLine)*.5f;

				// Draw a dashed line to connect them
				LinePoints[0] = FVector2f( StartLine,   UnwarpedScrubVerticalClip-1.f );
				LinePoints[1] = FVector2f( FMath::Max(HalfPos - 10.f, StartLine), UnwarpedScrubVerticalClip-1.f );

				FSlateDrawElement::MakeDashedLines(
					OutDrawElements,
					LayerId++,
					AllottedGeometry.ToPaintGeometry(),
					CopyTemp(LinePoints),
					DrawEffects,
					FColor(212, 147, 20),
					2.f,
					5.f,
					StartLine - OriginPixelX
				);

				LinePoints[0] = FVector2f( FMath::Min(HalfPos + 10.f, EndLine),   UnwarpedScrubVerticalClip-1.f );
				LinePoints[1] = FVector2f( EndLine, UnwarpedScrubVerticalClip-1.f );

				FSlateDrawElement::MakeDashedLines(
					OutDrawElements,
					LayerId++,
					AllottedGeometry.ToPaintGeometry(),
					CopyTemp(LinePoints),
					DrawEffects,
					FColor(212, 147, 20),
					2.f,
					5.f,
					StartLine - OriginPixelX
				);

				FSlateDrawElement::MakeBox(
					OutDrawElements,
					LayerId + 1,
					AllottedGeometry.ToPaintGeometry(
						FVector2f(12.f, 12.f),
						FSlateLayoutTransform(FVector2f( HalfPos-6.f, UnwarpedScrubVerticalClip-6.f ))
					),
					FAppStyle::GetBrush( TEXT( "Sequencer.Tracks.TimeWarp" ) ),
					DrawEffects,
					TimeWarpColor.CopyWithNewOpacity(0.75f)
				);
			}
		}
	}

	return LayerId;
}

TArray<TRange<FFrameNumber>> FSequencerTimeSliderController::GetMarkedFrameRanges() const
{
	const TArray<FMovieSceneMarkedFrame> MarkedFrames = TimeSliderArgs.MarkedFrames.Get(TArray<FMovieSceneMarkedFrame>());

	TArray<TRange<FFrameNumber>> MarkedFrameRanges;
	MarkedFrameRanges.Reserve(MarkedFrames.Num());

	for (const FMovieSceneMarkedFrame& MarkedFrame : MarkedFrames)
	{
		MarkedFrameRanges.Add(TRange<FFrameNumber>::Inclusive(MarkedFrame.GetStartFrame(), MarkedFrame.GetEndFrame()));
	}

	return MarkedFrameRanges;
}

void FSequencerTimeSliderController::SetStoppedPosition(FFrameTime InTime)
{
	if (TSharedPtr<ISequencer> SequencerPtr = WeakSequencer.Pin())
	{
		SequencerPtr->SetLocalTimeDirectly(InTime);
	}
}

void FSequencerTimeSliderController::SetPlaybackStatus(ETimeSliderPlaybackStatus InStatus)
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	switch (InStatus)
	{
		case ETimeSliderPlaybackStatus::Jumping:
		{
			Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Jumping);
			break;
		}
		case ETimeSliderPlaybackStatus::Paused:
		{
			Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Paused);
			break;
		}
		case ETimeSliderPlaybackStatus::Playing:
		{
			Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Playing);
			break;
		}
		case ETimeSliderPlaybackStatus::Scrubbing:
		{
			Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Scrubbing);
			break;
		}
		case ETimeSliderPlaybackStatus::Stepping:
		{
			Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Stepping);
			break;
		}
		default:
		case ETimeSliderPlaybackStatus::Stopped:
		{
			//Call Pause() instead of SetPlaybackStatus(EMovieScenePlayerStatus::Stopped)
			//so the correct delegates/evals can happen so all systems like audio are probably stopped (Pause set's Stopped status).
			Sequencer->Pause();
			break;
		}
	}
}

ETimeSliderPlaybackStatus FSequencerTimeSliderController::GetPlaybackStatus() const
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return ETimeSliderPlaybackStatus::Stopped;
	}

	const EMovieScenePlayerStatus::Type Status = Sequencer->GetPlaybackStatus();
	switch (Status)
	{
		case EMovieScenePlayerStatus::Jumping:
			return ETimeSliderPlaybackStatus::Jumping;
		case EMovieScenePlayerStatus::Paused:
			return ETimeSliderPlaybackStatus::Paused;
		case EMovieScenePlayerStatus::Playing:
			return ETimeSliderPlaybackStatus::Playing;
		case EMovieScenePlayerStatus::Scrubbing:
			return ETimeSliderPlaybackStatus::Scrubbing;
		case EMovieScenePlayerStatus::Stepping:
			return ETimeSliderPlaybackStatus::Stepping;
		case EMovieScenePlayerStatus::Stopped:
			return ETimeSliderPlaybackStatus::Stopped;
	}

	return ETimeSliderPlaybackStatus::Stopped;
}

TSharedPtr<SWidget> FSequencerTimeSliderController::OpenContextMenu(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	using namespace UE::Sequencer::MarkedFrameContextMenu;

	if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
	{
		const FScrubRangeToScreen ScrubRangeToScreen(GetViewRange(), InGeometry.Size);

		FSequencerMarkedFrameContextMenu::FArgs MarkedFrameArgs;
		MarkedFrameArgs.WeakSequencer = Sequencer;
		MarkedFrameArgs.WeakTimeSliderController = AsShared();
		MarkedFrameArgs.Geometry = InGeometry;
		MarkedFrameArgs.PointerEvent = InPointerEvent;
		MarkedFrameArgs.FrameNumber = ComputeFrameTimeFromMouse(InGeometry, InPointerEvent.GetScreenSpacePosition(), ScrubRangeToScreen).FrameNumber;

		if (const TSharedPtr<SWidget> MarkedFrameMenu = FSequencerMarkedFrameContextMenu::GenerateMarkedFrameContextMenu(MarkedFrameArgs))
		{
			return MarkedFrameMenu;
		}
	}

	static const FName MenuName("Sequencer.TimelineMenu");
	if (!UToolMenus::Get()->IsMenuRegistered(MenuName))
	{
		UToolMenu* TimelineMenu = UToolMenus::Get()->RegisterMenu(MenuName, NAME_None, EMultiBoxType::Menu);
		TimelineMenu->bSearchable = false;
		TimelineMenu->bShouldCloseWindowAfterMenuSelection = true;
		
		TimelineMenu->AddDynamicSection(NAME_None, FNewToolMenuDelegate::CreateLambda([](UToolMenu* const InMenu)
		{
			USequencerTimeSliderControllerMenuContext* Context = InMenu->FindContext<USequencerTimeSliderControllerMenuContext>();
			if (!Context)
			{
				return;
			}
			
			TSharedPtr<FSequencerTimeSliderController> TimeSliderController = Context->WeakTimeSliderController.Pin();
            if (!TimeSliderController.IsValid())
            {
            	return;
            }

            TSharedPtr<FSequencer> Sequencer = TimeSliderController->WeakSequencer.Pin();
            if (!Sequencer.IsValid())
            {
            	return;
            }

			const bool bReadOnly = Sequencer->IsReadOnly();
			const FGeometry& MyGeometry = Context->Geometry;
			const FPointerEvent& MouseEvent = Context->PointerEvent;
			const FFrameNumber& FrameNumber = Context->FrameNumber;
				
			FText CurrentTimeText = FText::FromString(Sequencer->GetNumericTypeInterface()->ToString(FrameNumber.Value));
			// SequencerPlaybackRangeMenu
			{
				FToolMenuSection& Section = InMenu->AddSection("SequencerPlaybackRangeMenu", FText::Format(LOCTEXT("PlaybackRangeTextFormat", "Playback Range ({0}):"), CurrentTimeText));
			
				TRange<FFrameNumber> PlaybackRange = TimeSliderController->TimeSliderArgs.PlaybackRange.Get();
				TOptional<TRange<FFrameNumber>> SubSequenceRange = TimeSliderController->TimeSliderArgs.SubSequenceRange.Get();

				Section.AddMenuEntry(
					"SetPlaybackStart",
					LOCTEXT("SetPlaybackStart", "Set Start Time"),
					FText(),
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateLambda([TimeSliderController, FrameNumber]
						{
							TimeSliderController->SetPlaybackRangeStart(FrameNumber);
						}),
						FCanExecuteAction::CreateLambda([TimeSliderController, FrameNumber, PlaybackRange]
						{
							return !TimeSliderController->TimeSliderArgs.IsPlaybackRangeLocked.Get() && FrameNumber < UE::MovieScene::DiscreteExclusiveUpper(PlaybackRange);
						})
					)
				);
						
				Section.AddMenuEntry(
					"SetPlaybackEnd",
					LOCTEXT("SetPlaybackEnd", "Set End Time"),
					FText(),
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateLambda([TimeSliderController, FrameNumber]
						{
							TimeSliderController->SetPlaybackRangeEnd(FrameNumber);
						}),
						FCanExecuteAction::CreateLambda([TimeSliderController, FrameNumber, PlaybackRange]
						{
							return !TimeSliderController->TimeSliderArgs.IsPlaybackRangeLocked.Get() && FrameNumber >= UE::MovieScene::DiscreteInclusiveLower(PlaybackRange);
						})
					)
				);

				Section.AddMenuEntry(
					"ConformToSubsequenceRange",
					LOCTEXT("ConformToSubsequenceRange", "Conform to Range"),
					LOCTEXT("ConformToSubsequenceRangeTooltip", "Conform the start and end time to the extents of the subsequence range"),
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateLambda([TimeSliderController, SubSequenceRange]
						{
							TimeSliderController->SetPlaybackRangeStart(SubSequenceRange.GetValue().GetLowerBoundValue());
							TimeSliderController->SetPlaybackRangeEnd(SubSequenceRange.GetValue().GetUpperBoundValue());
						}),
						FCanExecuteAction::CreateLambda([TimeSliderController, SubSequenceRange]
						{
							return !TimeSliderController->TimeSliderArgs.IsPlaybackRangeLocked.Get() && SubSequenceRange.IsSet();
						})
					)
				);

				Section.AddMenuEntry(
					"ToggleLocked",
						LOCTEXT("ToggleLocked", "Locked"),
						LOCTEXT("ToggleLockedTooltip", "Lock/Unlock the playback range"),
						FSlateIcon(),
						FUIAction(
							FExecuteAction::CreateLambda([TimeSliderController]
							{
								TimeSliderController->TimeSliderArgs.OnTogglePlaybackRangeLocked.ExecuteIfBound();
							}),
							FCanExecuteAction::CreateLambda([bReadOnly]{ return !bReadOnly; }),
							FIsActionChecked::CreateLambda([TimeSliderController]
							{
								return TimeSliderController->TimeSliderArgs.IsPlaybackRangeLocked.Get();
							})
						),
						EUserInterfaceActionType::ToggleButton
					);
			}

			// SequencerSelectionRangeMenu
			{
				TRange<FFrameNumber> SelectionRange = TimeSliderController->TimeSliderArgs.SelectionRange.Get();
				FToolMenuSection& Section = InMenu->AddSection("SequencerSelectionRangeMenu", FText::Format(LOCTEXT("SelectionRangeTextFormat", "Selection Range ({0}):"), CurrentTimeText));

				Section.AddMenuEntry(
					"SetSelectionStart",
					LOCTEXT("SetSelectionStart", "Set Selection Start"),
					FText(),
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateLambda([TimeSliderController, FrameNumber]
						{
							TimeSliderController->SetSelectionRangeStart(FrameNumber);
						}),
						FCanExecuteAction::CreateLambda([SelectionRange, FrameNumber]
						{
							return SelectionRange.IsEmpty() || FrameNumber < UE::MovieScene::DiscreteExclusiveUpper(SelectionRange);
						})
					)
				);

				Section.AddMenuEntry(
					"SetSelectionEnd",
					LOCTEXT("SetSelectionEnd", "Set Selection End"),
					FText(),
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateLambda([TimeSliderController, FrameNumber]
						{
							TimeSliderController->SetSelectionRangeEnd(FrameNumber);
						}),
						FCanExecuteAction::CreateLambda([SelectionRange, FrameNumber]
						{
							return SelectionRange.IsEmpty() || FrameNumber >= UE::MovieScene::DiscreteInclusiveLower(SelectionRange);
						})
					)
				);

				Section.AddMenuEntry(
					"ClearSelectionRange",
					LOCTEXT("ClearSelectionRange", "Clear Selection Range"),
					FText(),
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateLambda([TimeSliderController]
						{
							TimeSliderController->TimeSliderArgs.OnSelectionRangeChanged.ExecuteIfBound(TRange<FFrameNumber>::Empty());
						}),
						FCanExecuteAction::CreateLambda([SelectionRange]
						{
							return !SelectionRange.IsEmpty();
						})
					)
				);
			}

			// SequencerParentChainMenu
			{
				UMovieSceneCompiledDataManager* CompiledDataManager = Sequencer->GetEvaluationTemplate().GetCompiledDataManager();
				const FMovieSceneSequenceHierarchy* Hierarchy = CompiledDataManager->FindHierarchy(Sequencer->GetEvaluationTemplate().GetCompiledDataID());

				if (Hierarchy)
				{
					FToolMenuSection& Section = InMenu->AddSection("SequencerParentChainMenu", LOCTEXT("TimeSpace", "Time Space"));

					TArray<FMovieSceneSequenceID> ParentChain = TimeSliderController->TimeSliderArgs.ScrubPositionParentChain.Get();
					for (FMovieSceneSequenceID ParentID : ParentChain)
					{
						FText ParentText = Sequencer->GetRootMovieSceneSequence()->GetDisplayName();

						for (const TTuple<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& Pair : Hierarchy->AllSubSequenceData())
						{
							if (Pair.Key == ParentID && Pair.Value.GetSequence())
							{
								ParentText = Pair.Value.GetSequence()->GetDisplayName();
								break;
							}
						}

						Section.AddMenuEntry(
							FName(*ParentText.ToString()),
							ParentText,
							FText::Format(LOCTEXT("DisplayTimeSpace", "Display time in the space of {0}"), ParentText),
							FSlateIcon(),
							FUIAction(
								FExecuteAction::CreateLambda([TimeSliderController, ParentID]
								{
									TimeSliderController->TimeSliderArgs.OnScrubPositionParentChanged.ExecuteIfBound(ParentID);
								}),
								FCanExecuteAction(),
								FIsActionChecked::CreateLambda([TimeSliderController, ParentID]
								{
									return TimeSliderController->TimeSliderArgs.ScrubPositionParent.Get() == MovieSceneSequenceID::Invalid
									? ParentID == TimeSliderController->TimeSliderArgs.ScrubPositionParentChain.Get().Last()
									: TimeSliderController->TimeSliderArgs.ScrubPositionParent.Get() == ParentID;
								})
							),
							EUserInterfaceActionType::RadioButton
						);
					}
				}
			}

			// SequencerMarksAndMarkRangesMenu
			{
				FToolMenuSection& Section = InMenu->AddSection(TEXT("SequencerMarksAndMarkRangesMenu")
					, FText::GetEmpty(), FToolMenuInsert(NAME_None, EToolMenuInsertType::First));

				const TWeakPtr<FSequencerTimeSliderController> WeakTimeSliderController = TimeSliderController;
				const TWeakPtr<FSequencer> WeakSequencer = Sequencer;

				Section.AddEntry(FToolMenuEntry::InitSubMenu(TEXT("MarksAndMarkRanges")
					, LOCTEXT("MarksAndMarkRanges_Label", "Marks and Mark Ranges")
					, LOCTEXT("MarksAndMarkRanges_Tooltip", "Create, edit, delete, and display marks and mark ranges")
					, FNewToolMenuDelegate::CreateLambda([WeakTimeSliderController
							, WeakSequencer
							, MyGeometry
							, MouseEvent
							, FrameNumber](UToolMenu* const InSubMenu)
						{
							FSequencerMarkedFrameContextMenu::FArgs Args;
							Args.WeakSequencer = WeakSequencer;
							Args.WeakTimeSliderController = WeakTimeSliderController;
							Args.Geometry = MyGeometry;
							Args.PointerEvent = MouseEvent;
							Args.FrameNumber = FrameNumber;
							FSequencerMarkedFrameContextMenu::AddTimelineMarkedFramesSections(InSubMenu, Args);
						})
					, FUIAction()
					, EUserInterfaceActionType::None)
				);
			}
		}));
	}
	
	USequencerTimeSliderControllerMenuContext* TimeSliderContext = NewObject<USequencerTimeSliderControllerMenuContext>();
	TimeSliderContext->WeakTimeSliderController = AsWeak();
	TimeSliderContext->Geometry = InGeometry;
	TimeSliderContext->PointerEvent = InPointerEvent;
	TimeSliderContext->FrameNumber = ComputeFrameTimeFromMouse(
		InGeometry,
		InPointerEvent.GetScreenSpacePosition(),
		FScrubRangeToScreen(GetViewRange(), InGeometry.Size)
	).FrameNumber;

	USequencerToolMenuContext* SequencerContext = NewObject<USequencerToolMenuContext>();
	SequencerContext->WeakSequencer = WeakSequencer;

	FToolMenuContext MenuContext;
	MenuContext.AddObject(TimeSliderContext);
	MenuContext.AddObject(SequencerContext);
	return UToolMenus::Get()->GenerateWidget(MenuName, MenuContext);
}

void FSequencerTimeSliderController::ClampViewRange(double& NewRangeMin, double& NewRangeMax)
{
	bool bNeedsClampSet = false;
	double NewClampRangeMin = TimeSliderArgs.ClampRange.Get().GetLowerBoundValue();
	if ( NewRangeMin < TimeSliderArgs.ClampRange.Get().GetLowerBoundValue() )
	{
		NewClampRangeMin = NewRangeMin;
		bNeedsClampSet = true;
	}

	double NewClampRangeMax = TimeSliderArgs.ClampRange.Get().GetUpperBoundValue();
	if ( NewRangeMax > TimeSliderArgs.ClampRange.Get().GetUpperBoundValue() )
	{
		NewClampRangeMax = NewRangeMax;
		bNeedsClampSet = true;
	}

	if (bNeedsClampSet)
	{
		SetClampRange(NewClampRangeMin, NewClampRangeMax);
	}
}

void FSequencerTimeSliderController::SetViewRange( double NewRangeMin, double NewRangeMax, EViewRangeInterpolation Interpolation )
{
	// Undersized splitter drags can produce degenerate values that cause an infinite zoom.
	// Reject only fully degenerate inputs so ranges starting or ending at 0 still apply where the clamp range allows.
	if ((NewRangeMin == 0.0 && NewRangeMax == 0.0)
		|| !FMath::IsFinite(NewRangeMin)
		|| !FMath::IsFinite(NewRangeMax))
	{
		return;
	}

	// Clamp to a minimum size to avoid zero-sized or negative visible ranges
	double MinVisibleTimeRange = FFrameNumber(1) / GetTickResolution();
	TRange<double> ExistingViewRange  = GetViewRange();
	TRange<double> ExistingClampRange = TimeSliderArgs.ClampRange.Get();

	if (NewRangeMax == ExistingViewRange.GetUpperBoundValue())
	{
		if (NewRangeMin > NewRangeMax - MinVisibleTimeRange)
		{
			NewRangeMin = NewRangeMax - MinVisibleTimeRange;
		}
	}
	else if (NewRangeMax < NewRangeMin + MinVisibleTimeRange)
	{
		NewRangeMax = NewRangeMin + MinVisibleTimeRange;
	}

	// Clamp to the clamp range, dropping empty intersections instead of publishing them
	TRange<double> NewRange = TRange<double>::Intersection(TRange<double>(NewRangeMin, NewRangeMax), ExistingClampRange);
	if (NewRange.IsEmpty())
	{
		return;
	}

	// Re-apply the minimum size when the intersection shrank the range below it, capped to the clamp range.
	// A clamp bound can be open, and a clamp narrower than the minimum caps the result to the whole clamp range.
	if (NewRange.Size<double>() < MinVisibleTimeRange)
	{
		double ExpandedMax = NewRange.GetLowerBoundValue() + MinVisibleTimeRange;
		if (!ExistingClampRange.GetUpperBound().IsOpen())
		{
			ExpandedMax = FMath::Min(ExpandedMax, ExistingClampRange.GetUpperBoundValue());
		}

		double ExpandedMin = ExpandedMax - MinVisibleTimeRange;
		if (!ExistingClampRange.GetLowerBound().IsOpen())
		{
			ExpandedMin = FMath::Max(ExpandedMin, ExistingClampRange.GetLowerBoundValue());
		}

		NewRange = TRange<double>(ExpandedMin, ExpandedMax);
	}

	TimeSliderArgs.OnViewRangeChanged.ExecuteIfBound( NewRange, Interpolation );

	if( !TimeSliderArgs.ViewRange.IsBound() )
	{
		// The  output is not bound to a delegate so we'll manage the value ourselves (no animation)
		TimeSliderArgs.ViewRange.Set( NewRange );
	}
}

void FSequencerTimeSliderController::SetClampRange( double NewRangeMin, double NewRangeMax )
{
	// Reject degenerate input, a non finite, inverted, or narrower than one tick clamp range would permanently freeze the view
	const double MinVisibleTimeRange = FFrameNumber(1) / GetTickResolution();
	if (!FMath::IsFinite(NewRangeMin)
		|| !FMath::IsFinite(NewRangeMax)
		|| NewRangeMax - NewRangeMin < MinVisibleTimeRange)
	{
		return;
	}

	const TRange<double> NewRange(NewRangeMin, NewRangeMax);

	TimeSliderArgs.OnClampRangeChanged.ExecuteIfBound(NewRange);

	if( !TimeSliderArgs.ClampRange.IsBound() )
	{	
		// The  output is not bound to a delegate so we'll manage the value ourselves (no animation)
		TimeSliderArgs.ClampRange.Set(NewRange);
	}
}

void FSequencerTimeSliderController::SetPlayRange( FFrameNumber RangeStart, int32 RangeDuration )
{
	check(RangeDuration >= 0);

	const TRange<FFrameNumber> NewRange(RangeStart, RangeStart + RangeDuration);

	TimeSliderArgs.OnPlaybackRangeChanged.ExecuteIfBound(NewRange);

	if( !TimeSliderArgs.PlaybackRange.IsBound() )
	{
		// The  output is not bound to a delegate so we'll manage the value ourselves (no animation)
		TimeSliderArgs.PlaybackRange.Set(NewRange);
	}
}

void FSequencerTimeSliderController::SetSelectionRange(const TRange<FFrameNumber>& NewRange)
{
	TimeSliderArgs.OnSelectionRangeChanged.ExecuteIfBound(NewRange);
}

bool FSequencerTimeSliderController::ZoomByDelta( float InDelta, float MousePositionFraction )
{
	TRange<double> LocalViewRange = GetViewRange().GetAnimationTarget();
	double LocalViewRangeMax = LocalViewRange.GetUpperBoundValue();
	double LocalViewRangeMin = LocalViewRange.GetLowerBoundValue();
	const double OutputViewSize = LocalViewRangeMax - LocalViewRangeMin;
	const double OutputChange = OutputViewSize * InDelta;

	double NewViewOutputMin = LocalViewRangeMin - (OutputChange * MousePositionFraction);
	double NewViewOutputMax = LocalViewRangeMax + (OutputChange * (1.f - MousePositionFraction));

	if( NewViewOutputMin < NewViewOutputMax )
	{
		ClampViewRange(NewViewOutputMin, NewViewOutputMax);
		SetViewRange(NewViewOutputMin, NewViewOutputMax, EViewRangeInterpolation::Animated);
		return true;
	}

	return false;
}

void FSequencerTimeSliderController::PanByDelta( float InDelta )
{
	TRange<double> LocalViewRange = GetViewRange().GetAnimationTarget();

	double CurrentMin = LocalViewRange.GetLowerBoundValue();
	double CurrentMax = LocalViewRange.GetUpperBoundValue();

	// Adjust the delta to be a percentage of the current range
	InDelta *= ScrubConstants::ScrollPanFraction * (CurrentMax - CurrentMin);

	double NewViewOutputMin = CurrentMin + InDelta;
	double NewViewOutputMax = CurrentMax + InDelta;

	ClampViewRange(NewViewOutputMin, NewViewOutputMax);
	SetViewRange(NewViewOutputMin, NewViewOutputMax, EViewRangeInterpolation::Animated);
}


bool FSequencerTimeSliderController::HitTestRangeStart(const FScrubRangeToScreen& RangeToScreen, const TRange<double>& Range, float HitPixel) const
{
	static float BrushSizeInStateUnits = 6.f, DragToleranceSlateUnits = 2.f, MouseTolerance = 2.f;
	const FFrameNumber RangeStartTick = GetTickResolution().AsFrameTime(Range.GetLowerBoundValue()).RoundToFrame();
	const float  RangeStartPixel = GetRangeStartPixel(RangeStartTick, RangeToScreen);

	// Hit test against the brush region to the right of the playback start position, +/- DragToleranceSlateUnits
	return HitPixel >= RangeStartPixel - MouseTolerance - DragToleranceSlateUnits &&
		HitPixel <= RangeStartPixel + MouseTolerance + BrushSizeInStateUnits + DragToleranceSlateUnits;
}

bool FSequencerTimeSliderController::HitTestRangeEnd(const FScrubRangeToScreen& RangeToScreen, const TRange<double>& Range, float HitPixel) const
{
	static float BrushSizeInStateUnits = 6.f, DragToleranceSlateUnits = 2.f, MouseTolerance = 2.f;
	const FFrameNumber RangeEndTick = GetTickResolution().AsFrameTime(Range.GetUpperBoundValue()).RoundToFrame();
	const float  RangeEndPixel = GetRangeEndPixel(RangeEndTick, RangeToScreen);

	// Hit test against the brush region to the left of the playback end position, +/- DragToleranceSlateUnits
	return HitPixel >= RangeEndPixel - MouseTolerance - BrushSizeInStateUnits - DragToleranceSlateUnits &&
		HitPixel <= RangeEndPixel + MouseTolerance + DragToleranceSlateUnits;
}

bool FSequencerTimeSliderController::HitTestRangeHandles(const FScrubRangeToScreen& InRangeToScreen, const float InHitPixel) const
{
	if (GetHitTestScrubPixelMetrics(InRangeToScreen).HandleRangePx.Contains(InHitPixel))
	{
		return false;
	}

	const FFrameRate TickResolution = GetTickResolution();

	const TRange<double> SelectionRange = TimeSliderArgs.SelectionRange.Get() / TickResolution;
	if (!SelectionRange.IsEmpty()
		&& (HitTestRangeEnd(InRangeToScreen, SelectionRange, InHitPixel)
			|| HitTestRangeStart(InRangeToScreen, SelectionRange, InHitPixel)))
	{
		return true;
	}

	if (TimeSliderArgs.IsPlaybackRangeLocked.Get())
	{
		return false;
	}

	const TRange<double> PlaybackRange = TimeSliderArgs.PlaybackRange.Get() / TickResolution;

	return HitTestRangeEnd(InRangeToScreen, PlaybackRange, InHitPixel)
		|| HitTestRangeStart(InRangeToScreen, PlaybackRange, InHitPixel);
}

FSequencerTimeSliderController::FMarkedFrameHitTestContext::FMarkedFrameHitTestContext(const FSequencerTimeSliderController& InController)
{
	// Every hit test rejects hidden marks and empty mark arrays before reading them, so skip
	// fetching state those tests can never read
	if (InController.GetMarkedFrameDisplayMode() == EMarkedFrameDisplayMode::Hidden)
	{
		return;
	}

	MarkedFrames = InController.TimeSliderArgs.MarkedFrames.Get();
	if (MarkedFrames.IsEmpty())
	{
		return;
	}

	GlobalMarkedFrames = InController.TimeSliderArgs.GlobalMarkedFrames.Get();
}

// Out of line because TUniquePtr needs the complete FScopedMarkedFrameLayout, which is private to the module
FSequencerTimeSliderController::FMarkedFrameHitTestContext::~FMarkedFrameHitTestContext() = default;

const UE::Sequencer::FScopedMarkedFrameLayout& FSequencerTimeSliderController::FMarkedFrameHitTestContext::GetLayout(
	const EMarkedFrameDisplayMode InDisplayMode, const float InLayerHeight, const bool bInBuildRows) const
{
	TUniquePtr<UE::Sequencer::FScopedMarkedFrameLayout>& Layout = bInBuildRows ? RowLayout : BandLayout;
	if (!Layout)
	{
		Layout = MakeUnique<UE::Sequencer::FScopedMarkedFrameLayout>(GlobalMarkedFrames, MarkedFrames
			, InDisplayMode, InLayerHeight, bInBuildRows);
	}

	return *Layout;
}

namespace UE::Sequencer::Private
{

/**
 * Accumulates loop hits so overlapping marks and mark ranges resolve to the single mark, then to the
 * selected one, keeping hit tests in agreement with the draw order (see the DrawItems sort in
 * DrawMarkedFrames)
 */
struct FTopMostMarkHit
{
	void Accumulate(const int32 InMarkIndex, const bool bInIsSelected, const bool bInIsRange)
	{
		// Mark ranges draw before single marks, so a single mark is on top in every display mode except
		// while the mark range itself is hovered, and a hit on one beats a coincident mark range whatever
		// either one's selection state.
		if (HitIndex != INDEX_NONE && bInIsRange != bHitIsRange)
		{
			if (!bInIsRange)
			{
				HitIndex = InMarkIndex;
				bHitIsSelected = bInIsSelected;
				bHitIsRange = false;
			}
			return;
		}

		if (bInIsSelected || !bHitIsSelected)
		{
			HitIndex = InMarkIndex;
			bHitIsSelected = bInIsSelected;
			bHitIsRange = bInIsRange;
		}
	}

	int32 HitIndex = INDEX_NONE;
	bool bHitIsSelected = false;
	bool bHitIsRange = false;
};

} // namespace UE::Sequencer::Private

bool FSequencerTimeSliderController::SetupMarkedFrameRangeHitTest(const FGeometry& InGeometry
	, const FMarkedFrameHitTestContext& InContext
	, TSharedPtr<FSequencer>& OutSequencer
	, EMarkedFrameDisplayMode& OutDisplayMode) const
{
	OutSequencer = WeakSequencer.Pin();
	if (!OutSequencer.IsValid() || !OutSequencer->GetSequencerSettings())
	{
		return false;
	}

	OutDisplayMode = GetMarkedFrameDisplayMode();
	if (OutDisplayMode == EMarkedFrameDisplayMode::Hidden)
	{
		return false;
	}

	return !InContext.MarkedFrames.IsEmpty() && InGeometry.Size.X > 0.f && InGeometry.Size.Y > 0.f;
}

bool FSequencerTimeSliderController::HitTestMark(const FGeometry& InGeometry
	, const FScrubRangeToScreen& InRangeToScreen
	, const float InHitPixel
	, const bool bInTestLabelBox
	, const FMarkedFrameHitTestContext& InContext
	, int32* OutMarkIndex
	, FFrameNumber* OutMarkFrameNumber
	, const TOptional<float> InHitPixelY) const
{
	using namespace ScrubConstants;

	if (OutMarkIndex)
	{
		*OutMarkIndex = INDEX_NONE;
	}
	if (OutMarkFrameNumber)
	{
		*OutMarkFrameNumber = 0;
	}

	TSharedPtr<FSequencer> Sequencer;
	EMarkedFrameDisplayMode MarkedFrameDisplayMode = EMarkedFrameDisplayMode::Hidden;
	if (!SetupMarkedFrameRangeHitTest(InGeometry, InContext, Sequencer, MarkedFrameDisplayMode))
	{
		return false;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InContext.MarkedFrames;

	// When a vertical hit position is provided, constrain each mark to its drawn row and below (matching
	// the row assignment in DrawMarkedFrames). The mark line draws from its row down through the slider,
	// so grabbing below the row stays possible while rows above are excluded. Without rows the whole
	// slider height remains grabbable.
	const UE::Sequencer::FScopedMarkedFrameLayout& MarkedFrameLayout = InContext.GetLayout(MarkedFrameDisplayMode
		, ScrubConstants::MarkedFrameLayerHeight, /*bInBuildRows=*/InHitPixelY.IsSet());
	const bool bUseRangeRows = MarkedFrameLayout.FitsRows(InGeometry.Size.Y);
	const FFrameRate TickResolution = GetTickResolution();
	const UE::Sequencer::FMarkedFrameSelection& MarkedFrameSelection = Sequencer->GetSelection().MarkedFrames;

	UE::Sequencer::Private::FTopMostMarkHit Hit;

	for (int32 MarkIndex = 0; MarkIndex < MarkedFrames.Num(); ++MarkIndex)
	{
		if (InHitPixelY.IsSet() && bUseRangeRows)
		{
			const int32 RowIndex = MarkedFrameLayout.GetMarkRowIndex(MarkedFrames[MarkIndex], /*bInIsGlobal=*/false, MarkIndex);
			const float RowOffsetY = MarkedFrameLayout.GetRowOffset(RowIndex, InGeometry.Size.Y);
			const float RowHeight = MarkedFrameLayout.GetRowHeight(RowIndex, InGeometry.Size.Y);
			const float HitPixelY = InHitPixelY.GetValue();

			if (RowHeight <= 0.f
				|| HitPixelY < RowOffsetY
				|| HitPixelY > FMath::FloorToFloat(InGeometry.Size.Y))
			{
				continue;
			}
		}

		const double Seconds = MarkedFrames[MarkIndex].GetStartFrame() / TickResolution;
		const float MarkPixel = InRangeToScreen.InputToLocalX(Seconds);

		// Hit test against the brush region to the left/right of the mark position, +/- DragToleranceSlateUnits
		bool bHit = (InHitPixel >= MarkPixel - MouseTolerance - DragToleranceSlateUnits &&
			 InHitPixel <= MarkPixel + MouseTolerance + BrushSizeInSlateUnits + DragToleranceSlateUnits) ||
			(InHitPixel >= MarkPixel - MouseTolerance - BrushSizeInSlateUnits - DragToleranceSlateUnits &&
			 InHitPixel <= MarkPixel + MouseTolerance + DragToleranceSlateUnits);

		// Hit test against the label box, which is the text size offset and grown by the margin.
		if (!bHit && bInTestLabelBox)
		{
			FVector2D TextPosition, TextSize;
			bool bDrawLeft;
			GetMarkLabelGeometry(InGeometry, InRangeToScreen, MarkedFrames[MarkIndex], TextPosition, TextSize, bDrawLeft);

			const FVector2D TextBoxSize = TextSize + MarkLabelBoxMargin + MarkLabelBoxWideMargin;
			bHit = bDrawLeft
				? InHitPixel >= MarkPixel - TextBoxSize.X && InHitPixel <= MarkPixel
				: InHitPixel >= MarkPixel && InHitPixel <= MarkPixel + TextBoxSize.X;
		}

		if (bHit)
		{
			Hit.Accumulate(MarkIndex, MarkedFrameSelection.IsSelected(MarkIndex), MarkedFrames[MarkIndex].IsRange());
		}
	}

	if (Hit.HitIndex == INDEX_NONE)
	{
		return false;
	}

	if (OutMarkIndex)
	{
		*OutMarkIndex = Hit.HitIndex;
	}
	if (OutMarkFrameNumber)
	{
		*OutMarkFrameNumber = MarkedFrames[Hit.HitIndex].GetStartFrame();
	}

	return true;
}

bool FSequencerTimeSliderController::HitTestMarkedFrameRange(const FGeometry& InGeometry
	, const FScrubRangeToScreen& InRangeToScreen
	, const FVector2D& InLocalMousePosition
	, const FMarkedFrameHitTestContext& InContext
	, int32* OutMarkIndex) const
{
	if (OutMarkIndex)
	{
		*OutMarkIndex = INDEX_NONE;
	}

	TSharedPtr<FSequencer> Sequencer;
	EMarkedFrameDisplayMode MarkedFrameDisplayMode = EMarkedFrameDisplayMode::Hidden;
	if (!SetupMarkedFrameRangeHitTest(InGeometry, InContext, Sequencer, MarkedFrameDisplayMode))
	{
		return false;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InContext.MarkedFrames;
	const UE::Sequencer::FScopedMarkedFrameLayout& MarkedFrameLayout = InContext.GetLayout(MarkedFrameDisplayMode
		, ScrubConstants::MarkedFrameLayerHeight, /*bInBuildRows=*/true);
	// When the band is too short to fit every row, DrawMarkedFrames collapses mark ranges into a single
	// row, so hit-testing must collapse too or rows below the first become unclickable
	const bool bUseRangeRows = MarkedFrameLayout.FitsRows(InGeometry.Size.Y);
	const FFrameRate TickResolution = GetTickResolution();
	const UE::Sequencer::FMarkedFrameSelection& MarkedFrameSelection = Sequencer->GetSelection().MarkedFrames;

	UE::Sequencer::Private::FTopMostMarkHit Hit;

	for (int32 MarkedFrameIndex = 0; MarkedFrameIndex < MarkedFrames.Num(); ++MarkedFrameIndex)
	{
		const FMovieSceneMarkedFrame& MarkedFrame = MarkedFrames[MarkedFrameIndex];

		const FFrameNumber StartFrame = MarkedFrame.GetStartFrame();
		const FFrameNumber EndFrame = MarkedFrame.GetEndFrame();
		if (EndFrame <= StartFrame)
		{
			continue;
		}

		const int32 RowIndex = bUseRangeRows ? MarkedFrameLayout.GetRowIndex(/*bInIsGlobal=*/false, MarkedFrameIndex) : 0;
		const float RowOffsetY = bUseRangeRows ? MarkedFrameLayout.GetRowOffset(RowIndex, InGeometry.Size.Y) : 0.f;
		const float RowHeight = MarkedFrameLayout.GetRowHeight(RowIndex, InGeometry.Size.Y);

		if (RowHeight <= 0.f
			|| InLocalMousePosition.Y < RowOffsetY
			|| InLocalMousePosition.Y > RowOffsetY + RowHeight)
		{
			continue;
		}

		const float StartPixel = InRangeToScreen.InputToLocalX(StartFrame / TickResolution);
		const float EndPixel = InRangeToScreen.InputToLocalX(EndFrame / TickResolution);
		if (InLocalMousePosition.X >= StartPixel && InLocalMousePosition.X <= EndPixel)
		{
			Hit.Accumulate(MarkedFrameIndex, MarkedFrameSelection.IsSelected(MarkedFrameIndex), MarkedFrame.IsRange());
		}
	}

	if (Hit.HitIndex == INDEX_NONE)
	{
		return false;
	}

	if (OutMarkIndex)
	{
		*OutMarkIndex = Hit.HitIndex;
	}

	return true;
}

bool FSequencerTimeSliderController::HitTestMarkedFrameRangeEdge(const FGeometry& InGeometry
	, const FScrubRangeToScreen& InRangeToScreen
	, const float InHitPixel
	, const bool bInHitStartEdge
	, const FMarkedFrameHitTestContext& InContext
	, int32* OutMarkIndex
	, const bool bInIncludeTimelineArea
	, const TOptional<float> InHitPixelY) const
{
	using namespace ScrubConstants;

	if (OutMarkIndex)
	{
		*OutMarkIndex = INDEX_NONE;
	}

	TSharedPtr<FSequencer> Sequencer;
	EMarkedFrameDisplayMode MarkedFrameDisplayMode = EMarkedFrameDisplayMode::Hidden;
	if (!SetupMarkedFrameRangeHitTest(InGeometry, InContext, Sequencer, MarkedFrameDisplayMode))
	{
		return false;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InContext.MarkedFrames;
	const UE::Sequencer::FScopedMarkedFrameLayout& MarkedFrameLayout = InContext.GetLayout(MarkedFrameDisplayMode
		, ScrubConstants::MarkedFrameLayerHeight, /*bInBuildRows=*/true);

	// When the band is too short to fit every row, DrawMarkedFrames collapses mark ranges into a single
	// row, so hit-testing must collapse too or rows below the first become unclickable
	const bool bUseRangeRows = MarkedFrameLayout.FitsRows(InGeometry.Size.Y);
	const FFrameRate TickResolution = GetTickResolution();
	const UE::Sequencer::FMarkedFrameSelection& MarkedFrameSelection = Sequencer->GetSelection().MarkedFrames;

	UE::Sequencer::Private::FTopMostMarkHit Hit;

	for (int32 MarkedFrameIndex = 0; MarkedFrameIndex < MarkedFrames.Num(); ++MarkedFrameIndex)
	{
		const FMovieSceneMarkedFrame& MarkedFrame = MarkedFrames[MarkedFrameIndex];

		const FFrameNumber StartFrame = MarkedFrame.GetStartFrame();
		const FFrameNumber EndFrame = MarkedFrame.GetEndFrame();
		if (EndFrame <= StartFrame)
		{
			continue;
		}

		const int32 RowIndex = bUseRangeRows ? MarkedFrameLayout.GetRowIndex(/*bInIsGlobal=*/false, MarkedFrameIndex) : 0;
		const float RowHeight = MarkedFrameLayout.GetRowHeight(RowIndex, InGeometry.Size.Y);
		if (RowHeight <= 0.f)
		{
			continue;
		}

		if (InHitPixelY.IsSet())
		{
			// Row-downward, matching HitTestMark and the drawn full-height edge lines. An edge is
			// grabbable from its own row down through the slider, never from rows above. Without a hit
			// pixel Y the test is horizontal-only, for the track area where the lines draw full-height.
			const float RowOffsetY = bUseRangeRows ? MarkedFrameLayout.GetRowOffset(RowIndex, InGeometry.Size.Y) : 0.f;
			const float RowEndY = bInIncludeTimelineArea ? FMath::FloorToFloat(InGeometry.Size.Y) : (RowOffsetY + RowHeight);
			const float HitPixelY = InHitPixelY.GetValue();
			if (HitPixelY < RowOffsetY || HitPixelY > RowEndY)
			{
				continue;
			}
		}

		const FFrameNumber EdgeFrame = bInHitStartEdge ? StartFrame : EndFrame;
		const float EdgePixel = InRangeToScreen.InputToLocalX(EdgeFrame / TickResolution);
		if (InHitPixel >= EdgePixel - MouseTolerance - BrushSizeInSlateUnits - DragToleranceSlateUnits
			&& InHitPixel <= EdgePixel + MouseTolerance + BrushSizeInSlateUnits + DragToleranceSlateUnits)
		{
			Hit.Accumulate(MarkedFrameIndex, MarkedFrameSelection.IsSelected(MarkedFrameIndex), MarkedFrame.IsRange());
		}
	}

	if (Hit.HitIndex == INDEX_NONE)
	{
		return false;
	}

	if (OutMarkIndex)
	{
		*OutMarkIndex = Hit.HitIndex;
	}

	return true;
}

bool FSequencerTimeSliderController::HitTestMarkedFrameRangeEitherEdge(const FGeometry& InGeometry
	, const FScrubRangeToScreen& InRangeToScreen
	, const float InHitPixel
	, const FMarkedFrameHitTestContext& InContext
	, int32* OutMarkIndex
	, bool* bOutIsStartEdge
	, const bool bInIncludeTimelineArea
	, const TOptional<float> InHitPixelY) const
{
	if (HitTestMarkedFrameRangeEdge(InGeometry, InRangeToScreen, InHitPixel, /*bInHitStartEdge=*/false, InContext, OutMarkIndex, bInIncludeTimelineArea, InHitPixelY))
	{
		if (bOutIsStartEdge)
		{
			*bOutIsStartEdge = false;
		}
		return true;
	}

	if (HitTestMarkedFrameRangeEdge(InGeometry, InRangeToScreen, InHitPixel, /*bInHitStartEdge=*/true, InContext, OutMarkIndex, bInIncludeTimelineArea, InHitPixelY))
	{
		if (bOutIsStartEdge)
		{
			*bOutIsStartEdge = true;
		}
		return true;
	}

	return false;
}

void FSequencerTimeSliderController::GetMarkLabelGeometry(const FGeometry& AllottedGeometry, const FScrubRangeToScreen& RangeToScreen, const FMovieSceneMarkedFrame& MarkedFrame, FVector2D& OutPosition, FVector2D& OutSize, bool& bIsDrawLeft) const
{
	double Seconds = MarkedFrame.GetStartFrame() / GetTickResolution();
	float MarkPixel = RangeToScreen.InputToLocalX(Seconds);

	const FString& LabelString = MarkedFrame.Label;
	FVector2D TextSize = FontMeasureService->Measure(LabelString, SmallLayoutFont);

	// Flip the text position if getting near the end of the view range
	bool bDrawLeft = (AllottedGeometry.Size.X - MarkPixel) < (TextSize.X + ScrubConstants::MarkLabelBoxMargin + ScrubConstants::MarkLabelBoxWideMargin);
	float TextPosition = bDrawLeft ? 
		MarkPixel - TextSize.X - ScrubConstants::MarkLabelBoxMargin : 
		MarkPixel + ScrubConstants::MarkLabelBoxMargin;

	OutPosition = FVector2D(TextPosition, 0);
	OutSize = TextSize;
	bIsDrawLeft = bDrawLeft;
}

FFrameTime FSequencerTimeSliderController::SnapTimeToNearestKey(const FPointerEvent& MouseEvent, const FScrubRangeToScreen& RangeToScreen, float CursorPos, FFrameTime InTime) const
{
	using namespace UE::Sequencer;

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return InTime;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return InTime;
	}

	if (TimeSliderArgs.OnGetNearestKey.IsBound())
	{
		ENearestKeyOption NearestKeyOption = ENearestKeyOption::NKO_None;

		if (SequencerSettings->GetSnapPlayTimeToKeys() || MouseEvent.IsShiftDown())
		{
			EnumAddFlags(NearestKeyOption, ENearestKeyOption::NKO_SearchKeys);
		}

		if (SequencerSettings->GetSnapPlayTimeToSections() || MouseEvent.IsShiftDown())
		{
			EnumAddFlags(NearestKeyOption, ENearestKeyOption::NKO_SearchSections);
		}

		if (SequencerSettings->GetSnapPlayTimeToMarkers() || MouseEvent.IsShiftDown())
		{
			EnumAddFlags(NearestKeyOption, ENearestKeyOption::NKO_SearchMarkers);
		}

		FFrameNumber NearestKey = TimeSliderArgs.OnGetNearestKey.Execute(InTime, NearestKeyOption);

		float LocalKeyPos = RangeToScreen.InputToLocalX( NearestKey / GetTickResolution() );
		static float MouseTolerance = 20.f;

		if (FMath::IsNearlyEqual(LocalKeyPos, CursorPos, MouseTolerance))
		{
			return NearestKey;
		}
	}

	return InTime;
}

void FSequencerTimeSliderController::SetPlaybackRangeStart(FFrameNumber NewStart)
{
	TRange<FFrameNumber> PlaybackRange = TimeSliderArgs.PlaybackRange.Get();

	NewStart = SnapSequencerTime(NewStart).FrameNumber;

	if (NewStart <= UE::MovieScene::DiscreteExclusiveUpper(PlaybackRange))
	{
		TimeSliderArgs.OnPlaybackRangeChanged.ExecuteIfBound(TRange<FFrameNumber>(NewStart, PlaybackRange.GetUpperBound()));
	}
}

void FSequencerTimeSliderController::SetPlaybackRangeEnd(FFrameNumber NewEnd)
{
	TRange<FFrameNumber> PlaybackRange = TimeSliderArgs.PlaybackRange.Get();

	NewEnd = SnapSequencerTime(NewEnd).FrameNumber;

	if (NewEnd >= UE::MovieScene::DiscreteInclusiveLower(PlaybackRange))
	{
		TimeSliderArgs.OnPlaybackRangeChanged.ExecuteIfBound(TRange<FFrameNumber>(PlaybackRange.GetLowerBound(), TRangeBound<FFrameNumber>::Exclusive(NewEnd)));
	}
}

void FSequencerTimeSliderController::SetSelectionRangeStart(FFrameNumber NewStart)
{
	TRange<FFrameNumber> SelectionRange = TimeSliderArgs.SelectionRange.Get();

	NewStart = SnapSequencerTime(NewStart).FrameNumber;

	if (SelectionRange.IsEmpty())
	{
		TimeSliderArgs.OnSelectionRangeChanged.ExecuteIfBound(TRange<FFrameNumber>(NewStart, NewStart + 1));
	}
	else if (NewStart <= UE::MovieScene::DiscreteExclusiveUpper(SelectionRange))
	{
		TimeSliderArgs.OnSelectionRangeChanged.ExecuteIfBound(TRange<FFrameNumber>(NewStart, SelectionRange.GetUpperBound()));
	}
}

void FSequencerTimeSliderController::SetSelectionRangeEnd(FFrameNumber NewEnd)
{
	TRange<FFrameNumber> SelectionRange = TimeSliderArgs.SelectionRange.Get();

	NewEnd = SnapSequencerTime(NewEnd).FrameNumber;

	if (SelectionRange.IsEmpty())
	{
		TimeSliderArgs.OnSelectionRangeChanged.ExecuteIfBound(TRange<FFrameNumber>(NewEnd - 1, NewEnd));
	}
	else if (NewEnd >= UE::MovieScene::DiscreteInclusiveLower(SelectionRange))
	{
		TimeSliderArgs.OnSelectionRangeChanged.ExecuteIfBound(TRange<FFrameNumber>(SelectionRange.GetLowerBound(), TRangeBound<FFrameNumber>::Exclusive(NewEnd)));
	}
}

void FSequencerTimeSliderController::HandleDragMark_NoDragType(const int32 InMarkIndex, const bool bInForDragStart)
{
	using namespace UE::Sequencer;

	TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	const USequencerSettings* const SequencerSettings = Sequencer.IsValid() ? Sequencer->GetSequencerSettings() : nullptr;
	if (!SequencerSettings || GetMarkedFrameDisplayMode() == EMarkedFrameDisplayMode::Hidden)
	{
		return;
	}

	FSequencerSelection& SequencerSelection = Sequencer->GetSelection();

	const FModifierKeysState ModifierKeys = FSlateApplication::Get().GetModifierKeys();
	const bool bToggleSelection = ModifierKeys.AreModifersDown(EModifierKey::Control) || ModifierKeys.AreModifersDown(EModifierKey::Shift);
	const bool bMarkAlreadySelected = SequencerSelection.MarkedFrames.IsSelected(InMarkIndex);

	// A plain grab of an unselected mark starts a mark only move, so the keys must not ride along.
	// Recorded here instead of clearing the key selection to enforce it, which threw the user's
	// selection away just for grabbing a mark.
	if (bInForDragStart)
	{
		bDragMarkCarriesKeySelection = bToggleSelection || bMarkAlreadySelected;
	}

	if (!bToggleSelection)
	{
		if (!bMarkAlreadySelected)
		{
			// Only the mark selection is exclusive. The keys, sections and outliner rows the user had
			// selected survive the grab.
			SequencerSelection.MarkedFrames.Empty();
			SequencerSelection.MarkedFrames.Select(InMarkIndex);
		}
	}
	else if (!bMarkAlreadySelected)
	{
		SequencerSelection.MarkedFrames.Select(InMarkIndex);
	}
	// Ctrl/Shift toggling never deselects the mark a drag is starting on. The move path only moves
	// selected marks.
	else if (!bInForDragStart)
	{
		SequencerSelection.MarkedFrames.Deselect(InMarkIndex);
	}

	// Drag starts are excluded so dragging a mark cannot deposit a selection range transaction mid drag
	if (!bInForDragStart)
	{
		SyncSelectionRangeToMarkRange(InMarkIndex);
	}
}

void FSequencerTimeSliderController::SyncSelectionRangeToMarkRange(const int32 InMarkIndex)
{
	using namespace UE::Sequencer;

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid() || !Sequencer->GetSelection().MarkedFrames.IsSelected(InMarkIndex))
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
	if (!MarkedFrames.IsValidIndex(InMarkIndex))
	{
		return;
	}

	FSequencerMarkedFrameHelper::SyncSelectionRangeToMarkRange(*Sequencer, MarkedFrames[InMarkIndex]);
}

void FSequencerTimeSliderController::CaptureMarkRangeContents(const int32 InMarkIndex)
{
	using namespace UE::Sequencer;

	DragMarkRangeKeys.Empty();
	DragMarkRangeSections.Empty();

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
	if (!MarkedFrames.IsValidIndex(InMarkIndex))
	{
		return;
	}

	const FMovieSceneMarkedFrame& MarkedFrame = MarkedFrames[InMarkIndex];

	// Only capture the contents of an actual mark range (non-zero width). A zero-width range holds
	// nothing, so a drag of a degenerate range moves the mark alone.
	if (!MarkedFrame.IsRange())
	{
		return;
	}

	const TRange<FFrameNumber> MarkRange = MarkedFrame.GetRange();
	const FFrameNumber MarkRangeStart = MarkRange.GetLowerBoundValue();
	const FFrameNumber MarkRangeEnd = MarkRange.GetUpperBoundValue();

	TSet<FSequencerSelectedKey> RangeKeys;
	TSet<TViewModelPtr<FSectionModel>> RangeSections;
	Sequencer->GatherInRange(MarkRange, &RangeKeys, &RangeSections);

	// GatherInRange reports a section with keys in the range through those keys rather than as a section,
	// so their sections go back in for the containment test below
	DragMarkRangeKeys.Reserve(RangeKeys.Num());
	for (const FSequencerSelectedKey& RangeKey : RangeKeys)
	{
		const TSharedPtr<FChannelModel> Channel = RangeKey.WeakChannel.Pin();
		if (!Channel.IsValid())
		{
			continue;
		}

		DragMarkRangeKeys.Emplace(FChannelOwnerIdentity::FromChannel(*Channel), RangeKey.KeyHandle);

		if (const TViewModelPtr<FSectionModel> SectionModel = Channel->FindAncestorOfType<FSectionModel>())
		{
			RangeSections.Add(SectionModel);
		}
	}

	// Only sections lying wholly inside the range move with it. GatherInRange reports every
	// section that merely overlaps, which would drag sections hanging outside the mark.
	for (const TViewModelPtr<FSectionModel>& SectionModel : RangeSections)
	{
		const TRange<FFrameNumber> SectionRange = SectionModel->GetRange();
		const bool bIsContainedSection = SectionRange.GetLowerBound().IsClosed()
			&& SectionRange.GetUpperBound().IsClosed()
			&& SectionRange.GetLowerBoundValue() >= MarkRangeStart
			&& SectionRange.GetUpperBoundValue() <= MarkRangeEnd;
		if (bIsContainedSection)
		{
			DragMarkRangeSections.Add(SectionModel->GetSection());
		}
	}
}

void FSequencerTimeSliderController::SelectMarksAtSameStartFrame(const int32 InMarkIndex)
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
	if (!MarkedFrames.IsValidIndex(InMarkIndex))
	{
		return;
	}

	const FFrameNumber DraggedStartFrame = MarkedFrames[InMarkIndex].GetStartFrame();

	UE::Sequencer::FMarkedFrameSelection& MarkedFrameSelection = Sequencer->GetSelection().MarkedFrames;
	for (int32 MarkIndex = 0; MarkIndex < MarkedFrames.Num(); ++MarkIndex)
	{
		if (MarkedFrames[MarkIndex].GetStartFrame() == DraggedStartFrame)
		{
			MarkedFrameSelection.Select(MarkIndex);
		}
	}
}

void FSequencerTimeSliderController::CaptureDragMarkedFrameStartFrames()
{
	DragMarkedFrameStartFrames.Empty();

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const UE::Sequencer::FMarkedFrameSelection& MarkedFrameSelection = Sequencer->GetSelection().MarkedFrames;
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
	for (const int32 MarkIndex : MarkedFrameSelection.GetSelected())
	{
		if (MarkedFrames.IsValidIndex(MarkIndex))
		{
			DragMarkedFrameStartFrames.Add(MarkIndex, MarkedFrames[MarkIndex].GetStartFrame());
		}
	}
}

void FSequencerTimeSliderController::ResetPendingMarkDrag()
{
	MarkDragCoalescer.Reset();
}

void FSequencerTimeSliderController::FlushPendingMarkDrag()
{
	MarkDragCoalescer.Flush();
}

void FSequencerTimeSliderController::HandleDragMark(const FFrameNumber& InLastDiffFrame)
{
	// A zero diff moves nothing and must not consume the frame's one inline apply
	if (InLastDiffFrame == 0)
	{
		return;
	}

	// Accumulate the incremental diff, a replaced diff would lose movement
	MarkDragCoalescer.Accumulate(InLastDiffFrame);
}

void FSequencerTimeSliderController::ApplyMarkDragDiff(const FFrameNumber& InDiffFrames)
{
	using namespace UE::Sequencer;

	if (InDiffFrames == 0)
	{
		return;
	}

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	if (DragMarkedFrameStartFrames.IsEmpty())
	{
		return;
	}

	const FSequencerSelection& SequencerSelection = Sequencer->GetSelection();
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();

	// The marks and their selection can change while the button is held (M hotkey, remote edits), so stop
	// the whole drag update when any captured mark no longer matches what this drag last wrote.
	for (const TPair<int32, FFrameNumber>& Pair : DragMarkedFrameStartFrames)
	{
		if (!MarkedFrames.IsValidIndex(Pair.Key) || MarkedFrames[Pair.Key].GetStartFrame() != Pair.Value)
		{
			DragMarkedFrameStartFrames.Empty();
			return;
		}
	}

	for (TPair<int32, FFrameNumber>& Pair : DragMarkedFrameStartFrames)
	{
		// Same rigid translation MoveMarkToFrame performs, using the already-fetched array instead
		// of re-executing the marks attribute getter once per mark per mouse move
		const FMovieSceneMarkedFrame& DraggedMarkedFrame = MarkedFrames[Pair.Key];
		const FFrameNumber NewStartFrame = DraggedMarkedFrame.GetStartFrame() + InDiffFrames;
		const FFrameNumber NewEndFrame = DraggedMarkedFrame.GetEndFrame() + InDiffFrames;
		TimeSliderArgs.OnSetMarkedFrame.ExecuteIfBound(Pair.Key, NewStartFrame, NewEndFrame);
		Pair.Value = NewStartFrame;
	}

	TSet<FSequencerSelectedKey> SelectedKeys;
	if (bDragMarkMovesRangeContents)
	{
		// A range body drag moves the contents captured at drag start, so the user's selected keys are
		// deliberately left out of the move
		const TSharedRef<FSequencerNodeTree> NodeTree = Sequencer->GetNodeTree();
		TSet<UMovieSceneSection*> RangeSections;
		KeyHelperUtils::ResolveCapturedRangeContents(*NodeTree, {}, DragMarkRangeSections, nullptr, &RangeSections);

		// Grouped partner sections move too, so the full moving set is expanded before the keys drop from it
		const TSet<UMovieSceneSection*> MovingSections = KeyHelperUtils::GetMovableSectionSet(RangeSections);
		if (!MovingSections.IsEmpty())
		{
			KeyHelperUtils::TransformSectionSelection(*Sequencer, MovingSections, InDiffFrames, 1.f, false);
		}

		// The keys resolve after the section transform, whose row rebuilds can replace the channel
		// models they resolve to. Keys in moving sections drop or they would move twice per drag update.
		KeyHelperUtils::ResolveCapturedRangeContents(*NodeTree, DragMarkRangeKeys, {}, &SelectedKeys, nullptr);
		for (TSet<FSequencerSelectedKey>::TIterator It = SelectedKeys.CreateIterator(); It; ++It)
		{
			if (MovingSections.Contains(It->Section))
			{
				It.RemoveCurrent();
			}
		}
	}
	// A plain grab of an unselected mark leaves the key selection alone, so it must be excluded here
	// rather than being empty by the time the drag reads it
	else if (bDragMarkCarriesKeySelection)
	{
		FSequencerSelectedKey::AppendKeySelection(SelectedKeys, SequencerSelection.KeySelection);
	}

	if (!SelectedKeys.IsEmpty())
	{
		KeyHelperUtils::TransformKeySelection(*Sequencer, SelectedKeys, InDiffFrames, 1.f, false);
	}
}

void FSequencerTimeSliderController::HandleDragMarkRangeEdge(const int32 InMarkIndex, const FFrameNumber& InFrameNumber, const bool bInDragStart)
{
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
	if (!MarkedFrames.IsValidIndex(InMarkIndex))
	{
		return;
	}

	const FMovieSceneMarkedFrame& MarkedFrame = MarkedFrames[InMarkIndex];
	const FFrameNumber StartFrame = MarkedFrame.GetStartFrame();
	const FFrameNumber EndFrame = MarkedFrame.GetEndFrame();

	// The marks can change while the button is held (Delete key, remote edits), shifting another mark
	// into the captured index. Its bounds no longer match what this drag last wrote, so stop instead of
	// resizing a mark the user never grabbed.
	if (StartFrame != DragMarkedFrameBounds.GetLowerBoundValue()
		|| EndFrame != DragMarkedFrameBounds.GetUpperBoundValue())
	{
		return;
	}

	const FFrameNumber SnappedFrameNumber = SnapSequencerTime(InFrameNumber).FrameNumber;

	FFrameNumber NewStartFrame = StartFrame;
	FFrameNumber NewEndFrame = EndFrame;

	if (bInDragStart)
	{
		NewStartFrame = SnappedFrameNumber;
	}
	else
	{
		NewEndFrame = SnappedFrameNumber;
	}

	// Allow the dragged edge to cross the opposite one. Normalize the range and flip which edge this drag
	// controls so the grabbed handle keeps following the cursor as the mark range's new opposite edge.
	bool bDraggingStartEdge = bInDragStart;
	if (NewEndFrame < NewStartFrame)
	{
		Swap(NewStartFrame, NewEndFrame);
		bDraggingStartEdge = !bDraggingStartEdge;
		MouseDragType = bInDragStart ? DRAG_MARK_END : DRAG_MARK_START;
	}

	// Preserve a minimal mark range instead of collapsing to a mark or crossing into a sub-frame sliver
	// when snapping is off. One display frame, not one tick, so the minimum mark range is actually visible
	// and stays on the whole-frame grid. Push the dragged edge back out. The anchored edge stays put.
	const FFrameNumber MinMarkRangeLength = UE::Sequencer::FSequencerMarkedFrameHelper::GetMinMarkRangeLength(GetDisplayRate(), GetTickResolution());
	if (NewEndFrame - NewStartFrame < MinMarkRangeLength)
	{
		if (bDraggingStartEdge)
		{
			NewStartFrame = NewEndFrame - MinMarkRangeLength;
		}
		else
		{
			NewEndFrame = NewStartFrame + MinMarkRangeLength;
		}
	}

	DragMarkedFrameBounds = TRange<FFrameNumber>(NewStartFrame, NewEndFrame);
	TimeSliderArgs.OnSetMarkedFrame.ExecuteIfBound(InMarkIndex, NewStartFrame, NewEndFrame);
}

void FSequencerTimeSliderController::ClearMarkSelection()
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	// The mark the open edit dialog is editing stays selected through the clear
	const int32 DialogMarkedFrameIndex = UE::Sequencer::SMarkedFrameEdit::GetOpenDialogMarkedFrameIndex(Sequencer.ToSharedRef());
	const int32 KeepMarkedFrameIndex = TimeSliderArgs.MarkedFrames.Get().IsValidIndex(DialogMarkedFrameIndex)
		? DialogMarkedFrameIndex
		: INDEX_NONE;

	UE::Sequencer::FMarkedFrameSelection& MarkedFrameSelection = Sequencer->GetSelection().MarkedFrames;
	const TSet<int32>& SelectedMarkedFrames = MarkedFrameSelection.GetSelected();

	// Skip the no-op case so plain scrub clicks don't flash the selection or rebuild the sidebar
	if (KeepMarkedFrameIndex != INDEX_NONE
		&& SelectedMarkedFrames.Num() == 1
		&& SelectedMarkedFrames.Contains(KeepMarkedFrameIndex))
	{
		return;
	}

	MarkedFrameSelection.Empty();

	if (KeepMarkedFrameIndex != INDEX_NONE)
	{
		MarkedFrameSelection.Select(KeepMarkedFrameIndex);
	}
}

void FSequencerTimeSliderController::AddMarkAtFrame(const FFrameNumber InFrameNumber)
{
	TimeSliderArgs.OnAddMarkedFrame.ExecuteIfBound(InFrameNumber);
}

void FSequencerTimeSliderController::MoveMarkToFrame(const int32 InMarkIndex, const FFrameNumber InFrameNumber)
{
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
	MoveMarkToFrame(MarkedFrames, InMarkIndex, InFrameNumber);
}

void FSequencerTimeSliderController::MoveMarkToFrame(const TArray<FMovieSceneMarkedFrame>& InMarkedFrames, const int32 InMarkIndex, const FFrameNumber InFrameNumber)
{
	FFrameNumber EndFrame = InFrameNumber;
	if (InMarkedFrames.IsValidIndex(InMarkIndex))
	{
		const FMovieSceneMarkedFrame& MarkedFrame = InMarkedFrames[InMarkIndex];
		EndFrame = MarkedFrame.GetEndFrame() + (InFrameNumber - MarkedFrame.GetStartFrame());
	}

	TimeSliderArgs.OnSetMarkedFrame.ExecuteIfBound(InMarkIndex, InFrameNumber, EndFrame);
}

void FSequencerTimeSliderController::SetMarkAtFrame(const int32 InMarkIndex, const FFrameNumber InFrameNumber)
{
	MoveMarkToFrame(InMarkIndex, InFrameNumber);
}

void FSequencerTimeSliderController::DeleteSelectedMarks()
{
	using namespace UE::Sequencer;

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	UMovieSceneSequence* FocusedMovieSequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FocusedMovieSequence)
	{
		return;
	}

	UMovieScene* FocusedMovieScene = FocusedMovieSequence->GetMovieScene();
	if (!FocusedMovieScene)
	{
		return;
	}

	if (FocusedMovieScene->IsReadOnly())
	{
		FSequencerUtilities::ShowReadOnlyError();
		return;
	}

	FMarkedFrameSelection& MarkedFrameSelection = Sequencer->GetSelection().MarkedFrames;
	if (MarkedFrameSelection.Num() == 0)
	{
		return;
	}

	// Sort descending so deleting at higher indices doesn't shift the lower ones.
	TArray<int32> SortedIndices = MarkedFrameSelection.GetSelected().Array();
	SortedIndices.Sort([](int32 A, int32 B) { return A > B; });

	const FScopedTransaction DeleteTransaction(NSLOCTEXT("Sequencer", "DeleteSelectedMarkedFrames_Transaction", "Delete Selected Marks and Mark Ranges"));

	FocusedMovieScene->Modify();
	for (int32 Index : SortedIndices)
	{
		FocusedMovieScene->DeleteMarkedFrame(Index);
	}

	MarkedFrameSelection.Empty();

	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
}

void FSequencerTimeSliderController::DeleteAllMarks()
{
	TimeSliderArgs.OnDeleteMarkedFrames.ExecuteIfBound(EMarkedFrameType::SingleFrame);
}

TSharedPtr<ISequencer> FSequencerTimeSliderController::GetSequencer() const
{
	return WeakSequencer.Pin();
}

void FSequencerTimeSliderController::ResetMouseInput()
{
	bPanning = false;
	bMouseDownInRegion = false;
	MouseDownPosition.Reset();
	LastMousePosition.Reset();
}

EMarkedFrameDisplayMode FSequencerTimeSliderController::GetMarkedFrameDisplayMode() const
{
	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return EMarkedFrameDisplayMode::SequencerDefault;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	return SequencerSettings ? SequencerSettings->GetMarkedFrameDisplayMode() : EMarkedFrameDisplayMode::SequencerDefault;
}

void FSequencerTimeSliderController::SetMarkedFrameDisplayMode(const EMarkedFrameDisplayMode InDisplayMode)
{
	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	if (USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings())
	{
		SequencerSettings->SetMarkedFrameDisplayMode(InDisplayMode);
	}
}

float FSequencerTimeSliderController::GetMarkedFrameHeaderHeight() const
{
	return GetMarkedFrameLayerHeight();
}

float FSequencerTimeSliderController::GetMajorTickHeight() const
{
	using namespace UE::Sequencer;

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return ScrubConstants::DefaultMajorTickHeight;
	}

	const TSharedPtr<FSequencerEditorViewModel> EditorViewModel = Sequencer->GetViewModel();
	if (!EditorViewModel.IsValid())
	{
		return ScrubConstants::DefaultMajorTickHeight;
	}

	const TViewModelPtr<IClockExtension> Clock = EditorViewModel->GetRootSequenceModel().ImplicitCast();
	if (!Clock.IsValid())
	{
		return ScrubConstants::DefaultMajorTickHeight;
	}

	return Clock->GetCustomMajorTickSize(Sequencer);
}

float FSequencerTimeSliderController::GetTickStripHeight() const
{
	return GetMajorTickHeight() + ScrubConstants::MajorTickLabelInset;
}

float FSequencerTimeSliderController::GetMarkedFrameLayerHeight() const
{
	return GetMarkedFrameLayerHeight(GetMarkedFrameBandRowCount());
}

float FSequencerTimeSliderController::GetMarkedFrameLayerHeight(const int32 InRowCount) const
{
	return InRowCount > 0 ? InRowCount * ScrubConstants::MarkedFrameLayerHeight : 0.f;
}

bool FSequencerTimeSliderController::ReservesSingleMarkRow() const
{
	return false;
}

int32 FSequencerTimeSliderController::GetMarkedFrameBandRowCount() const
{
	return GetMarkedFrameBandRowCount(GetMarkedFrameBandLayout());
}

int32 FSequencerTimeSliderController::GetMarkedFrameBandRowCount(const FMarkedFrameBandLayout& InBandLayout) const
{
	return ReservesSingleMarkRow() ? InBandLayout.TotalRowCount : InBandLayout.LayerCount;
}

int32 FSequencerTimeSliderController::GetMarkedFrameBandRowCount(const UE::Sequencer::FScopedMarkedFrameLayout& InLayout) const
{
	return ReservesSingleMarkRow() ? InLayout.GetRowCount() : InLayout.GetLayerCount();
}

FSequencerTimeSliderController::FMarkedFrameBandLayout FSequencerTimeSliderController::GetMarkedFrameBandLayout() const
{
	FMarkedFrameBandLayout Out;

	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return Out;
	}

	const EMarkedFrameDisplayMode MarkedFrameDisplayMode = GetMarkedFrameDisplayMode();
	if (MarkedFrameDisplayMode == EMarkedFrameDisplayMode::Hidden)
	{
		return Out;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderArgs.MarkedFrames.Get();
	const TArray<FMovieSceneMarkedFrame>& GlobalMarkedFrames = TimeSliderArgs.GlobalMarkedFrames.Get();
	if (MarkedFrames.Num() < 1 && GlobalMarkedFrames.Num() < 1)
	{
		return Out;
	}

	// Without mark ranges there is still the single-mark row. It adds no height to the main timeline, which
	// draws that row over its time slider, but the SimpleView timeline reserves it to keep marks off its tick labels.
	if (!UE::Sequencer::FScopedMarkedFrameLayout::ContainsMarkedFrameRange(MarkedFrames)
		&& !UE::Sequencer::FScopedMarkedFrameLayout::ContainsMarkedFrameRange(GlobalMarkedFrames))
	{
		Out.TotalRowCount = 1;
		return Out;
	}

	// Stack mode draws marks and mark ranges together on one row on the single base-timeline strip, adding no height
	if (!UE::Sequencer::FScopedMarkedFrameLayout::UseRows(MarkedFrameDisplayMode))
	{
		Out.TotalRowCount = 1;
		return Out;
	}

	Out.Layout = MakeUnique<UE::Sequencer::FScopedMarkedFrameLayout>(GlobalMarkedFrames,
		MarkedFrames,
		MarkedFrameDisplayMode,
		ScrubConstants::MarkedFrameLayerHeight,
		/*bInBuildRows=*/true
	);

	Out.TotalRowCount = Out.Layout->GetRowCount();
	Out.LayerCount = Out.Layout->GetLayerCount();

	return Out;
}

FSequencerTimeSliderController::FMarkedFrameBandGeometry FSequencerTimeSliderController::FMarkedFrameBandGeometry::Compute(const FGeometry& InGeometry
	, const float InLayerHeight, const float InMinBaseTimelineHeight)
{
	FMarkedFrameBandGeometry Out;

	const FVector2D LocalSize = InGeometry.GetLocalSize();
	const float FullWidth = LocalSize.X;
	const float FullHeight = LocalSize.Y;

	Out.BaseTimelineHeight = InLayerHeight > 0.f ? FMath::Max(0.f, FullHeight - InLayerHeight) : FullHeight;
	Out.bUseBand = InLayerHeight > 0.f && Out.BaseTimelineHeight > InMinBaseTimelineHeight;

	Out.ContentGeometry = InGeometry;

	if (!Out.bUseBand)
	{
		// Without a band, everything maps to the full widget so callers can use the geometries unconditionally
		Out.BaseTimelineHeight = FullHeight;
		Out.BaseGeometry = InGeometry;
		Out.RowsGeometry = InGeometry;

		return Out;
	}

	Out.BaseGeometry = InGeometry.MakeChild(
		FVector2f(FullWidth, Out.BaseTimelineHeight),
		FSlateLayoutTransform(FVector2f(0.f, InLayerHeight))
	);
	Out.RowsGeometry = InGeometry.MakeChild(
		FVector2f(FullWidth, InLayerHeight),
		FSlateLayoutTransform(FVector2f(0.f, 0.f))
	);

	return Out;
}

#undef LOCTEXT_NAMESPACE
