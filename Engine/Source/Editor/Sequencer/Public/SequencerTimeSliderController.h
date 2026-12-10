// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AbandonedDragCleanup.h"
#include "CoreMinimal.h"
#include "Curves/KeyHandle.h"
#include "Input/CursorReply.h"
#include "Input/Reply.h"
#include "MVVM/Selection/ChannelOwnerIdentity.h"
#include "Widgets/SWidget.h"
#include "ITimeSlider.h"
#include "ISequencerModule.h"
#include "SequencerDragUpdateCoalescer.h"
#include "TimeSliderArgs.h"

class FSlateWindowElementList;
struct FContextMenuSuppressor;
struct FGeometry;
struct FPointerEvent;
struct FSlateBrush;
class FSlateFontMeasure;
class FSequencer;
class IPropertyTypeCustomization;
class UMovieSceneSection;
class USequencerSettings;
enum class EMarkedFrameDisplayMode : uint8;

namespace UE::Sequencer
{
	class FScopedMarkedFrameLayout;
}

/**
 * A time slider controller for sequencer
 * Draws and manages time data for a Sequencer
 */
class FSequencerTimeSliderController : public ITimeSliderController, public TSharedFromThis<FSequencerTimeSliderController>
{
public:
	FSequencerTimeSliderController( const FTimeSliderArgs& InArgs, TWeakPtr<FSequencer> InWeakSequencer );
	~FSequencerTimeSliderController();

	/**
	* Determines the optimal spacing between tick marks in the slider for a given pixel density
	* Increments until a minimum amount of slate units specified by MinTick is reached
	*
	* @param InPixelsPerInput	The density of pixels between each input
	* @param MinTick			The minimum slate units per tick allowed
	* @param MinTickSpacing	The minimum tick spacing in time units allowed
	* @return the optimal spacing in time units
	*/
	float DetermineOptimalSpacing(float InPixelsPerInput, uint32 MinTick, float MinTickSpacing) const;

	virtual const FTimeSliderArgs& GetTimeSliderArgs() const { return TimeSliderArgs; }

	/** ITimeSliderController Interface */
	virtual int32 OnPaintTimeSlider( bool bMirrorLabels, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled ) const override;
	virtual FReply OnMouseButtonDown(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointEvent) override;
	virtual FReply OnMouseButtonUp(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnMouseButtonDoubleClick(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnMouseMove(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnMouseWheel(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual void OnMouseLeave(SWidget& OwnerWidget, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnTimeSliderMouseButtonDown(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnTimeSliderMouseButtonDoubleClick(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnTimeSliderMouseMove(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FCursorReply OnCursorQuery( const SWidget& OwnerWidget, const FGeometry& MyGeometry, const FPointerEvent& CursorEvent ) const override;
	virtual double ComputeHeight() const override;
	virtual void OnMouseCaptureLost() override;
	virtual void OnFocusLost(SWidget& OwnerWidget, const FFocusEvent& InFocusEvent) override;
	/** End ITimeSliderController Interface */

	/** Get the owning sequencer instance */
	TSharedPtr<ISequencer> GetSequencer() const;

	/** Get the current play rate for this controller */
	virtual FFrameRate GetDisplayRate() const override { return TimeSliderArgs.DisplayRate.Get(); }

	/** Get the current tick resolution for this controller */
	virtual FFrameRate GetTickResolution() const override { return TimeSliderArgs.TickResolution.Get(); }

	/** Get the current view range for this controller */
	virtual FAnimatedRange GetViewRange() const override { return TimeSliderArgs.ViewRange.Get(); }

	/** Get the current clamp range for this controller in seconds. */
	virtual FAnimatedRange GetClampRange() const override { return TimeSliderArgs.ClampRange.Get(); }

	/** Get the current play range for this controller */
	virtual TRange<FFrameNumber> GetPlayRange() const override { return TimeSliderArgs.PlaybackRange.Get(TRange<FFrameNumber>()); }

	/** Get the time bounds for this controller. The time bounds should be a subset of the playback range. */
	virtual TRange<FFrameNumber> GetTimeBounds() const override { return TimeSliderArgs.TimeBounds.Get(TRange<FFrameNumber>()); }

	/** Get the selection range */
	virtual TRange<FFrameNumber> GetSelectionRange() const override { return TimeSliderArgs.SelectionRange.Get(TRange<FFrameNumber>()); }

	/** Get the current marked frames for this controller, one inclusive frame range per mark or mark range */
	virtual TArray<TRange<FFrameNumber>> GetMarkedFrameRanges() const override;

	/** Get the current time for the Scrub handle which indicates what range is being evaluated. */
	virtual FFrameTime GetScrubPosition() const override { return TimeSliderArgs.ScrubPosition.Get(FFrameTime()); }

	/** Set the current time for the handle when playback is stopped*/
	virtual void SetStoppedPosition(FFrameTime InTime) override;

	/** Get the current time for the Scrub handle which indicates what range is being evaluated. */
	virtual void SetScrubPosition(FFrameTime InTime, bool bEvaluate) override { CommitScrubPosition(InTime, GetPlaybackStatus() == ETimeSliderPlaybackStatus::Scrubbing, bEvaluate); }

	/** Set the playback status for the controller*/
	virtual void SetPlaybackStatus(ETimeSliderPlaybackStatus InStatus) override;

	/** Get the playback status for the controller, by default it is ETimeSliderPlaybackStatus::Stopped */
	virtual ETimeSliderPlaybackStatus GetPlaybackStatus() const override;

	/**
	 * Clamp the given range to the clamp range 
	 *
	 * @param NewRangeMin		The new lower bound of the range
	 * @param NewRangeMax		The new upper bound of the range
	 */	
	virtual void ClampViewRange(double& NewRangeMin, double& NewRangeMax);

	/**
	 * Set a new range based on a min, max and an interpolation mode
	 * 
	 * @param NewRangeMin		The new lower bound of the range
	 * @param NewRangeMax		The new upper bound of the range
	 * @param Interpolation		How to set the new range (either immediately, or animated)
	 */
	virtual void SetViewRange( double NewRangeMin, double NewRangeMax, EViewRangeInterpolation Interpolation ) override;

	/**
	 * Set a new clamp range based on a min, max
	 * 
	 * @param NewRangeMin		The new lower bound of the clamp range
	 * @param NewRangeMax		The new upper bound of the clamp range
	 */
	virtual void SetClampRange( double NewRangeMin, double NewRangeMax ) override;

	/**
	 * Set a new playback range based on a min, max
	 * 
	 * @param RangeStart		The new lower bound of the playback range
	 * @param RangeDuration		The total number of frames that we play for
	 */
	virtual void SetPlayRange( FFrameNumber RangeStart, int32 RangeDuration ) override;

	/**
	 * Set a new selection range
	 * 
	 * @param NewRange		The new selection range
	 */
	virtual void SetSelectionRange(const TRange<FFrameNumber>& NewRange) override;

	/**
	 * Zoom the range by a given delta.
	 * 
	 * @param InDelta		The total amount to zoom by (+ve = zoom out, -ve = zoom in)
	 * @param ZoomBias		Bias to apply to lower/upper extents of the range. (0 = lower, 0.5 = equal, 1 = upper)
	 */
	bool ZoomByDelta( float InDelta, float ZoomBias = 0.5f );

	/**
	 * Pan the range by a given delta
	 * 
	 * @param InDelta		The total amount to pan by (+ve = pan forwards in time, -ve = pan backwards in time)
	 */
	void PanByDelta( float InDelta );

	/**
	 * Draws major tick lines in the section view                                                              
	 */
	virtual int32 OnPaintViewArea( const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, bool bEnabled, const FPaintViewAreaArgs& Args ) const override;

	/**
	 * Call this method when the user's interaction has changed the scrub position
	 *
	 * @param NewValue				Value resulting from the user's interaction
	 * @param bIsScrubbing			True if done via scrubbing, false if just releasing scrubbing
	 * @param bEvaluate				If true evaluate, if not just change time
	 */
	void CommitScrubPosition(FFrameTime NewValue, bool bIsScrubbing, bool bEvaluate);

public:

	struct FScrubberMetrics
	{
		/** The extents of the current frame that the scrubber is on, in pixels */
		TRange<float> FrameExtentsPx;
		/** The pixel range that the scrubber handle (thumb) occupies */
		TRange<float> HandleRangePx;
		/** The style of the scrubber handle */
		ESequencerScrubberStyle Style;
		/** True when the current frame's extents should be drawn */
		bool bDrawExtents;
	};

	/** Utility struct for converting between scrub range space and local/absolute screen space */
	struct FScrubRangeToScreen
	{
		double ViewStart;
		float PixelsPerInput;

		FScrubRangeToScreen(const TRange<double>& InViewInput, const FVector2D& InWidgetSize)
		{
			float ViewInputRange = InViewInput.Size<double>();

			ViewStart = InViewInput.GetLowerBoundValue();
			PixelsPerInput = ViewInputRange > 0 ? (InWidgetSize.X / ViewInputRange) : 0;
		}

		/** Local Widget Space -> Curve Input domain. */
		double LocalXToInput(float ScreenX) const
		{
			return PixelsPerInput > 0 ? (ScreenX / PixelsPerInput) + ViewStart : ViewStart;
		}

		/** Local Widget Space -> Curve Input domain. */
		double LocalDeltaXToDeltaInput(float ScreenDeltaX) const
		{
			return PixelsPerInput > 0 ? (ScreenDeltaX / PixelsPerInput) : 0;
		}

		/** Curve Input domain -> local Widget Space */
		float InputToLocalX(double Input) const
		{
			return (Input - ViewStart) * PixelsPerInput;
		}
	};

	struct FDrawTickArgs
	{
		/** Geometry of the area */
		FGeometry AllottedGeometry;
		/** Culling rect of the area */
		FSlateRect CullingRect;
		/** Color of each tick */
		FLinearColor TickColor;
		/** Color of each tick's text, if displayed */
		FLinearColor TickTextColor;
		/** Offset in Y where to start the tick */
		float TickOffset;
		/** Height in of major ticks */
		float MajorTickHeight;
		/** Start layer for elements */
		int32 StartLayer;
		/** Draw effects to apply */
		ESlateDrawEffect DrawEffects;
		/** Whether or not to only draw major ticks */
		bool bOnlyDrawMajorTicks;
		/** Whether or not to mirror labels */
		bool bMirrorLabels;
		
	};

	bool IsEvaluating() const { return bIsEvaluating; }

	/** Set that's evaluating */
	void SetIsEvaluating()
	{
		bIsEvaluating = true;
	}

protected:

	FReply OnMouseButtonDownImpl(SWidget& WidgetOwner
		, const FGeometry& InGeometry
		, const FPointerEvent& InPointerEvent
		, const bool bInFromTimeSlider);

	FReply OnMouseButtonDoubleClickImpl(SWidget& WidgetOwner
		, const FGeometry& InGeometry
		, const FPointerEvent& InPointerEvent
		, const bool bInFromTimeSlider
		, const bool bInTryMarkEditDialog = true);

	/** Open the edit dialog for the mark or mark range under the cursor. Returns whether one was hit. */
	bool TryOpenMarkedFrameEditDialog(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent, const bool bInFromTimeSlider);

	virtual FReply OnMouseMoveImpl(SWidget& WidgetOwner
		, const FGeometry& InGeometry
		, const FPointerEvent& InPointerEvent
		, const bool bInFromTimeSlider);

	/** Recompute which mark or mark range the cursor hovers in the time slider band. The selection and
	 * playback range handles suppress the hover at their frame unless bInIgnoreRangeHandles is set, which
	 * a middle press does because the handles never take it. */
	void UpdateMarkedFrameHover(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent, const bool bInIgnoreRangeHandles = false);

	virtual FReply OnMouseButtonUp_ContextMenu(SWidget& WidgetOwner, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent);
	virtual FReply OnMouseButtonUp_MouseDragType(SWidget& WidgetOwner
		, const FGeometry& InGeometry
		, const FPointerEvent& InPointerEvent
		, const FScrubRangeToScreen& InRangeToScreen
		, const FFrameTime& InMouseTime);

	virtual FReply OnMouseMove_LeftAndMiddleMouseDown(const FGeometry& InGeometry
		, const FPointerEvent& InPointerEvent
		, const bool bInFromTimeSlider
		, const FScrubRangeToScreen& InRangeToScreen
		, const USequencerSettings& InSequencerSettings);
	virtual FReply OnMouseMove_RightMouseDown(const FGeometry& InGeometry
		, const FPointerEvent& InPointerEvent, const USequencerSettings& InSequencerSettings);

	virtual void HandleDragMark_NoDragType(const int32 InMarkIndex, const bool bInForDragStart);
	void CaptureDragMarkedFrameStartFrames();
	virtual void HandleDragMark(const FFrameNumber& InLastDiffFrame);
	virtual void HandleDragMarkRangeEdge(const int32 InMarkIndex, const FFrameNumber& InFrameNumber, const bool bInDragStart);

	/** Sets the selection range to the mark range when the sync setting is on and the mark is selected */
	void SyncSelectionRangeToMarkRange(const int32 InMarkIndex);

	/** Capture the keys and fully contained sections inside a mark range so a Shift body drag moves them
	 * with the mark. The selection is left alone, so the drag carries the range's contents without the
	 * selection becoming them. */
	void CaptureMarkRangeContents(const int32 InMarkIndex);

	/** Select every mark that starts on the same frame as the specified mark, so an Alt drag moves them together */
	void SelectMarksAtSameStartFrame(const int32 InMarkIndex);

	/** Reset the mark-drag coalescing state for a new drag. */
	void ResetPendingMarkDrag();

	/** Apply any accumulated mark-drag diff immediately and cancel the scheduled flush. */
	void FlushPendingMarkDrag();

	/** Apply the mark-drag diff to the selected marks and keys. */
	void ApplyMarkDragDiff(const FFrameNumber& InDiffFrames);

	void ResetMouseDown(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent);

	/** End a transactional drag in progress (playback range, selection range, or mark). Other drag types are untouched. */
	void EndAnyInProgressTransactionalDrag();

	/** @return True while a drag whose begin delegate opened a transaction is in progress */
	bool HasTransactionalDrag() const;

	/** @return True while a drag the abandon cleanup can end is in progress. Scrubbing is excluded, see EndAnyInProgressTransactionalDrag. */
	virtual bool HasAbandonableDrag() const;

	/** Schedules CleanupAbandonedDrag for the next tick so a drag abandoned by capture or focus
	 * loss cannot leave its transaction open or its drag state behind */
	void DeferAbandonedDragCleanup();

	/** Ends the abandoned drag, overridable so subclasses run their own drag-end path */
	virtual void CleanupAbandonedDrag();

	/**
	 * Draw time tick marks
	 *
	 * @param OutDrawElements	List to add draw elements to
	 * @param ViewRange			The currently visible time range in seconds
	 * @param RangeToScreen		Time range to screen space converter
	 * @param InArgs			Parameters for drawing the tick lines
	 */
	void DrawTicks( FSlateWindowElementList& OutDrawElements, const TRange<double>& ViewRange, const FScrubRangeToScreen& RangeToScreen, FDrawTickArgs& InArgs ) const;

	/**
	 * Draw time tick marks
	 *
	 * @param OutDrawElements	List to add draw elements to
	 * @param ViewRange			The currently visible time range in seconds
	 * @param RangeToScreen		Time range to screen space converter
	 * @param InArgs			Parameters for drawing the tick lines
	 */
	void DrawLinearTicks(FSlateWindowElementList& OutDrawElements, const TRange<double>& ViewRange, const FScrubRangeToScreen& RangeToScreen, FDrawTickArgs& InArgs) const;

	/**
	 * Draw horizontal separator lines between tracks
	 */
	void DrawHorizontalTrackSeparatorLines(FSlateWindowElementList& OutDrawElements, FDrawTickArgs& InArgs) const;

	/**
	 * Draw the selection range.
	 *
	 * @return The new layer ID.
	 */
	int32 DrawSelectionRange(const FGeometry& InGeometry,
		const FSlateRect& InCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FScrubRangeToScreen& InRangeToScreen,
		const FPaintPlaybackRangeArgs& InRangeArgs) const;

	/**
	 * Draw the playback range.
	 *
	 * @return the new layer ID
	 */
	int32 DrawPlaybackRange(const FGeometry& InGeometry,
		const FSlateRect& InCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FScrubRangeToScreen& InRangeToScreen,
		const FPaintPlaybackRangeArgs& InRangeArgs) const;

	/** Draw playback range start/end markers only. */
	int32 DrawPlaybackRangeMarkers(const FGeometry& InGeometry,
		const FSlateRect& InCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FScrubRangeToScreen& InRangeToScreen,
		const FPaintPlaybackRangeArgs& InRangeArgs) const;

	/** Draw dimmed regions outside the playback range only. */
	int32 DrawPlaybackRangeExcludedRegions(const FGeometry& InGeometry,
		const FSlateRect& InCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FScrubRangeToScreen& InRangeToScreen,
		const FPaintPlaybackRangeArgs& InRangeArgs) const;

	/** @return True if ranges are presented aligned to the display frame boundaries that enclose them */
	virtual bool AreRangesDisplayFrameAligned() const;

	/**
	 * Maps the start of a range to the inclusive lower bound it is presented at.
	 *
	 * @param InRangeStartTick The inclusive lower bound of the range, in tick resolution.
	 *
	 * @return The presented inclusive lower bound, in tick resolution.
	 */
	FFrameTime GetRangeStartTickTime(const FFrameNumber InRangeStartTick) const;

	/**
	 * Maps the start of a range to the pixel that its start marker occupies.
	 *
	 * @param InRangeStartTick The inclusive lower bound of the range, in tick resolution.
	 * @param InRangeToScreen The mapping used to convert times into local pixels.
	 *
	 * @return The local X pixel, before any brush inset is applied.
	 */
	float GetRangeStartPixel(const FFrameNumber InRangeStartTick, const FScrubRangeToScreen& InRangeToScreen) const;

	/**
	 * Maps the end of a range to the exclusive upper bound it is presented at.
	 *
	 * @param InRangeEndTick The exclusive upper bound of the range, in tick resolution.
	 *
	 * @return The presented exclusive upper bound, in tick resolution.
	 */
	FFrameTime GetRangeEndTickTime(const FFrameNumber InRangeEndTick) const;

	/**
	 * Maps the end of a range to the pixel that its end marker occupies.
	 *
	 * @param InRangeEndTick The exclusive upper bound of the range, in tick resolution.
	 * @param InRangeToScreen The mapping used to convert times into local pixels.
	 *
	 * @return The local X pixel, before any brush inset is applied.
	 */
	float GetRangeEndPixel(const FFrameNumber InRangeEndTick, const FScrubRangeToScreen& InRangeToScreen) const;

	/**
	 * Maps the playback range to the pixels its start and end markers occupy.
	 *
	 * @param InRangeToScreen The mapping used to convert times into local pixels.
	 * @param OutRangeL The local X pixel of the start marker.
	 * @param OutRangeR The local X pixel of the end marker.
	 *
	 * @return False if there is no playback range to draw.
	 */
	bool GetPlaybackRangePixels(const FScrubRangeToScreen& InRangeToScreen, float& OutRangeL, float& OutRangeR) const;

	/**
	 * Maps the sub-sequence range to the pixels its start and end markers occupy.
	 *
	 * @param InRangeToScreen The mapping used to convert times into local pixels.
	 * @param OutRangeL The local X pixel of the start marker.
	 * @param OutRangeR The local X pixel of the end marker.
	 *
	 * @return False if there is no sub-sequence range to draw.
	 */
	bool GetSubSequenceRangePixels(const FScrubRangeToScreen& InRangeToScreen, float& OutRangeL, float& OutRangeR) const;

	/**
	 * Draw the playback range.
	 *
	 * @return the new layer ID
	 */
	int32 DrawSubSequenceRange(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FScrubRangeToScreen& RangeToScreen, const FPaintPlaybackRangeArgs& Args) const;

	/** Draw subsequence range start/end markers only. */
	int32 DrawSubSequenceRangeMarkers(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FScrubRangeToScreen& RangeToScreen, const FPaintPlaybackRangeArgs& Args) const;

	/** Draw dimmed regions outside the subsequence range only. */
	int32 DrawSubSequenceRangeExcludedRegions(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FScrubRangeToScreen& RangeToScreen, const FPaintPlaybackRangeArgs& Args) const;

	/** Draw subsequence boundary hash marks only. */
	int32 DrawSubSequenceRangeHashMarks(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FScrubRangeToScreen& RangeToScreen, const FPaintPlaybackRangeArgs& Args) const;

	/**
	 * Draw the vertical frames.
	 *
	 * @return the new layer ID
	 */
	int32 DrawVerticalFrames(const FGeometry& AllottedGeometry, const FScrubRangeToScreen& RangeToScreen, FSlateWindowElementList& OutDrawElements, int32 LayerId, const ESlateDrawEffect& DrawEffects) const;

	/**
	 * Draw the marked frames.
	 *
	 * @return the new layer ID
	 */
	int32 DrawMarkedFrames(const FGeometry& InGeometry,
		const FScrubRangeToScreen& InRangeToScreen,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const ESlateDrawEffect& InDrawEffects,
		const bool bInDrawLabels,
		const bool bInDrawMarkRangeFill = true,
		const bool bInOffsetRowsForSimpleView = false,
		const bool bInShortenVerticalLines = true,
		const TArray<FMovieSceneMarkedFrame>* InMarkedFrames = nullptr,
		const TArray<FMovieSceneMarkedFrame>* InGlobalMarkedFrames = nullptr,
		const UE::Sequencer::FScopedMarkedFrameLayout* InPrebuiltLayout = nullptr) const;

	/**
	 * Draw any scaling anchors.
	 *
	 * @return the new layer ID
	 */
	int32 DrawScalingAnchors( const FGeometry& AllottedGeometry, const FScrubRangeToScreen& RangeToScreen, FSlateWindowElementList& OutDrawElements, int32 LayerId, const ESlateDrawEffect& DrawEffects ) const;

	/**
	 * Hit test the lower bound of a range
	 */
	bool HitTestRangeStart(const FScrubRangeToScreen& RangeToScreen, const TRange<double>& Range, float HitPixel) const;

	/**
	 * Hit test the upper bound of a range
	 */
	bool HitTestRangeEnd(const FScrubRangeToScreen& RangeToScreen, const TRange<double>& Range, float HitPixel) const;

	/**
	 * Hit test the selection and playback range handles, the drag targets that outrank every mark. The
	 * scrub handle outranks them in turn, so a pixel on it is not a handle hit.
	 *
	 * @return Whether either bound of either range is hit
	 */
	bool HitTestRangeHandles(const FScrubRangeToScreen& InRangeToScreen, const float InHitPixel) const;

public:

	/** The vertical breakdown of a timeline into the marked frame mark range band and the base (tick/key) area below it */
	struct FMarkedFrameBandGeometry
	{
		/**
		 * Single source of truth for the marked frame band vs base-timeline vertical layout. Both timeline
		 * views derive their draw geometries here rather than recomputing the offsets inline.
		 * @param InMinBaseTimelineHeight Minimum base-timeline height for a band to be shown (major-tick height in the main
		 *        Sequencer, 0 in the SimpleView timeline)
		 */
		static FMarkedFrameBandGeometry Compute(const FGeometry& InGeometry
			, const float InLayerHeight, const float InMinBaseTimelineHeight);

		/** True when a mark range band is actually shown (layer height > 0 and enough room for the base timeline) */
		bool bUseBand = false;
		/** Height of the base tick/key timeline below the band */
		float BaseTimelineHeight = 0.f;
		/** Base tick/key timeline area (below the band) */
		FGeometry BaseGeometry;
		/** Full widget area (the band plus the base timeline always fill the widget) - used for full-height overlays */
		FGeometry ContentGeometry;
		/** Mark range rows strip only */
		FGeometry RowsGeometry;
	};

	/** Marked frame arrays fetched once per input event and shared by that event's chain of hit tests,
	 * so the chain pays for one fetch per array instead of one per test. Fetches nothing when marks are
	 * hidden or absent. The row layout built from these arrays is cached here for the same reason. */
	struct FMarkedFrameHitTestContext
	{
		FMarkedFrameHitTestContext(const FSequencerTimeSliderController& InController);
		~FMarkedFrameHitTestContext();

		/**
		 * Layout for these marks, built on first request and shared by every hit test run against this
		 * context. Row packing is O(n^2) in mark count, so an input event pays it once, not once per test.
		 * The two row-packing variants are cached separately. Every test in one event resolves the display
		 * mode from the same controller and passes the same layer height, so those are not part of the key.
		 */
		const UE::Sequencer::FScopedMarkedFrameLayout& GetLayout(const EMarkedFrameDisplayMode InDisplayMode
			, const float InLayerHeight
			, const bool bInBuildRows) const;

		TArray<FMovieSceneMarkedFrame> MarkedFrames;
		TArray<FMovieSceneMarkedFrame> GlobalMarkedFrames;

	private:
		/** Declared after the mark arrays so the layouts are destroyed before the arrays they point into */
		mutable TUniquePtr<UE::Sequencer::FScopedMarkedFrameLayout> RowLayout;
		mutable TUniquePtr<UE::Sequencer::FScopedMarkedFrameLayout> BandLayout;
	};

	virtual EMarkedFrameDisplayMode GetMarkedFrameDisplayMode() const;
	virtual void SetMarkedFrameDisplayMode(const EMarkedFrameDisplayMode InDisplayMode);

	/** @return Additional height required by marked frame range rows in the Sequencer timeline header */
	float GetMarkedFrameHeaderHeight() const;

	/**
	 * Hit test marks. When InHitPixelY is provided, each mark only hits from the row/lane it is
	 * drawn on (matching DrawMarkedFrames) downward - never from rows above. Without InHitPixelY the
	 * hit test is horizontal-only. Mark ranges hit at their start frame too, and a single mark hit wins
	 * over them, matching the draw order except while the mark range is hovered. A label box hit counts
	 * as a hit on its mark, so a mark's label wins over a mark range edge it covers.
	 *
	 * @return Whether a mark was hit. The hit mark's index is written to OutMarkIndex.
	 */
	bool HitTestMark(const FGeometry& InGeometry
		, const FScrubRangeToScreen& InRangeToScreen
		, const float InHitPixel
		, const bool bInTestLabelBox
		, const FMarkedFrameHitTestContext& InContext
		, int32* OutMarkIndex = nullptr
		, FFrameNumber* OutMarkFrameNumber = nullptr
		, const TOptional<float> InHitPixelY = TOptional<float>()) const;

	/**
	 * Hit test marked frame ranges in the tick/label area
	 *
	 * @return Whether a marked frame range was hit
	 */
	bool HitTestMarkedFrameRange(const FGeometry& InGeometry
		, const FScrubRangeToScreen& InRangeToScreen
		, const FVector2D& InLocalMousePosition
		, const FMarkedFrameHitTestContext& InContext
		, int32* OutMarkIndex = nullptr) const;

	/**
	 * Hit test the start or end edge of marked frame ranges in the tick/label area. When InHitPixelY is
	 * provided, each edge only hits from the row its range is drawn on downward - never from rows above.
	 * Without InHitPixelY the hit test is horizontal-only, for the track area where the edge lines draw
	 * full-height.
	 *
	 * @return Whether a marked frame range edge was hit
	 */
	bool HitTestMarkedFrameRangeEdge(const FGeometry& InGeometry
		, const FScrubRangeToScreen& InRangeToScreen
		, const float InHitPixel
		, const bool bInHitStartEdge
		, const FMarkedFrameHitTestContext& InContext
		, int32* OutMarkIndex = nullptr
		, const bool bInIncludeTimelineArea = false
		, const TOptional<float> InHitPixelY = TOptional<float>()) const;

	/**
	 * Hit test both edges of marked frame ranges, end edge before start edge, so both timelines grab
	 * the same edge when a mark range is narrower than the edge tolerance
	 *
	 * @return Whether either edge was hit. Which edge is written to bOutIsStartEdge when provided.
	 */
	bool HitTestMarkedFrameRangeEitherEdge(const FGeometry& InGeometry
		, const FScrubRangeToScreen& InRangeToScreen
		, const float InHitPixel
		, const FMarkedFrameHitTestContext& InContext
		, int32* OutMarkIndex = nullptr
		, bool* bOutIsStartEdge = nullptr
		, const bool bInIncludeTimelineArea = false
		, const TOptional<float> InHitPixelY = TOptional<float>()) const;

protected:

	/**
	 * Shared guards and state fetch for the marked frame range hit tests. Returns false when nothing
	 * can be hit (no sequencer or settings, marks hidden, no marks, or a zero-size geometry).
	 */
	bool SetupMarkedFrameRangeHitTest(const FGeometry& InGeometry
		, const FMarkedFrameHitTestContext& InContext
		, TSharedPtr<FSequencer>& OutSequencer
		, EMarkedFrameDisplayMode& OutDisplayMode) const;

	/**
	 * Get marked frame label box size
	 */
	void GetMarkLabelGeometry(const FGeometry& AllottedGeometry, const FScrubRangeToScreen& RangeToScreen, const FMovieSceneMarkedFrame& MarkedFrame, FVector2D& OutPosition, FVector2D& OutSize, bool& bIsDrawLeft) const;

	FFrameTime SnapTimeToNearestKey(const FPointerEvent& MouseEvent, const FScrubRangeToScreen& RangeToScreen, float CursorPos, FFrameTime InTime) const;

public:
	void SetPlaybackRangeStart(FFrameNumber NewStart);
	void SetPlaybackRangeEnd(FFrameNumber NewEnd);

	void SetSelectionRangeStart(FFrameNumber NewStart);
	void SetSelectionRangeEnd(FFrameNumber NewEnd);

	FFrameTime ComputeScrubTimeFromMouse(const FGeometry& Geometry, const FPointerEvent& MouseEvent, FScrubRangeToScreen RangeToScreen) const;
	FFrameTime ComputeFrameTimeFromMouse(const FGeometry& Geometry, FVector2D ScreenSpacePosition, FScrubRangeToScreen RangeToScreen, bool CheckSnapping = true) const;

	/**
	 * Get the pixel matrics of the Scrubber
	 * @param ScrubTime			The qualified time of the scrubber
	 * @param RangeToScreen		Range to screen helper
	 * @param DilationPixels	Number of pixels to dilate the handle by
	 * return FScrubberMetrics struct
	 */
	virtual FScrubberMetrics GetScrubPixelMetrics(const FQualifiedFrameTime& ScrubTime, const FScrubRangeToScreen& RangeToScreen, float DilationPixels = 0.f) const;

	/** Clear the mark selection, keeping the mark an open edit dialog is editing selected. A no-op when
	 * only that mark is selected, so plain scrub clicks don't flash the selection or rebuild the sidebar. */
	void ClearMarkSelection();
	void AddMarkAtFrame(const FFrameNumber InFrameNumber);

	/** Move the mark at the given index so its start lands on the given frame, translating the whole
	 * mark rigidly. A mark range keeps its length and a single-frame mark stays a single-frame mark. */
	void MoveMarkToFrame(const int32 InMarkIndex, const FFrameNumber InFrameNumber);

	/** MoveMarkToFrame against an already-fetched marks array, so drag loops run the marks attribute getter once per update */
	void MoveMarkToFrame(const TArray<FMovieSceneMarkedFrame>& InMarkedFrames, const int32 InMarkIndex, const FFrameNumber InFrameNumber);

	UE_DEPRECATED(5.9, "SetMarkAtFrame is deprecated. Use MoveMarkToFrame instead.")
	void SetMarkAtFrame(const int32 InMarkIndex, const FFrameNumber InFrameNumber);

	UE_DEPRECATED(5.9, "DeleteSelectedMarks is deprecated and no longer used. Delete marked frames directly on the UMovieScene instead.")
	void DeleteSelectedMarks();

	UE_DEPRECATED(5.9, "DeleteAllMarks is deprecated, no longer used, and deletes only single-frame marks, not mark ranges. Delete marked frames directly on the UMovieScene instead.")
	void DeleteAllMarks();

protected:
	virtual TSharedPtr<SWidget> OpenContextMenu(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent);

	FFrameTime SnapSequencerTime(FFrameTime InTime) const;

	FScrubberMetrics GetHitTestScrubPixelMetrics(const FScrubRangeToScreen& RangeToScreen) const;

	void ResetMouseInput();

	/** Major tick height from the sequence clock, or the default when it supplies none */
	float GetMajorTickHeight() const;

	/** Height the tick marks and their frame number labels occupy at the bottom of the base timeline */
	float GetTickStripHeight() const;

	/** @return Additional height required by the reserved marked frame band rows */
	float GetMarkedFrameLayerHeight() const;

	/** As above, from a count already fetched via GetMarkedFrameBandRowCount, to avoid rebuilding the row layout */
	float GetMarkedFrameLayerHeight(const int32 InRowCount) const;

	/** True when the marked frame band reserves a row for single marks. A timeline with a base strip tall
	 * enough to host that row draws it over its tick strip instead, so the row adds no height there. */
	virtual bool ReservesSingleMarkRow() const;

	/** Row layout and counts for the marked frame band. Layout holds the row layout built for the
	 * counts, for reuse in DrawMarkedFrames. Null when the guards exit before building one. */
	struct FMarkedFrameBandLayout
	{
		int32 LayerCount = 0;

		int32 TotalRowCount = 0;

		TUniquePtr<UE::Sequencer::FScopedMarkedFrameLayout> Layout;
	};

	/** Computes both counts above in one pass, keeping their shared guard chain and row layout in one place */
	FMarkedFrameBandLayout GetMarkedFrameBandLayout() const;

	/** Number of marked frame rows the band reserves height for */
	int32 GetMarkedFrameBandRowCount() const;

	/** As above, from a band layout or row layout already built, to avoid rebuilding it */
	int32 GetMarkedFrameBandRowCount(const FMarkedFrameBandLayout& InBandLayout) const;
	int32 GetMarkedFrameBandRowCount(const UE::Sequencer::FScopedMarkedFrameLayout& InLayout) const;

	/** Pointer back to the sequencer object */
	TWeakPtr<FSequencer> WeakSequencer;

	FTimeSliderArgs TimeSliderArgs;

	/** Brush for drawingthe fill area on the scrubber */
	const FSlateBrush* ScrubFillBrush;
	
	/** Brush for drawing a downwards facing scrub handle */
	const FSlateBrush* FrameBlockScrubHandleDownBrush, *VanillaScrubHandleDownBrush;

	/** Font measure service */
	TSharedPtr<FSlateFontMeasure> FontMeasureService;

	/** Font info for the marked frames labels */
	FSlateFontInfo SmallLayoutFont;
	FSlateFontInfo SmallBoldLayoutFont;
	
	/** Total mouse delta during dragging **/
	float DistanceDragged = 0.0f;

	/** Drag operations for this time controller */
	enum EDragType
	{
		DRAG_NONE,
		DRAG_SCRUBBING_TIME,
		DRAG_SETTING_RANGE,
		DRAG_PLAYBACK_START,
		DRAG_PLAYBACK_END,
		DRAG_SELECTION_START,
		DRAG_SELECTION_END,
		DRAG_MARK,
		DRAG_MARK_START,
		DRAG_MARK_END
	};
	EDragType MouseDragType = DRAG_NONE;
	
	/** If mouse down was in time scrubbing region, only allow setting time when mouse is pressed down in the region */
	bool bMouseDownInRegion = false;

	/** If we are currently panning the panel */
	bool bPanning = false;

	/** Mouse down position */
	TOptional<FVector2D> MouseDownPosition;
	
	/** Last mouse position */
	TOptional<FVector2D> LastMousePosition;

	/** Geometry on mouse down */
	FGeometry MouseDownGeometry;

	/** Playback range when the mouse is first pressed down */
	TRange<FFrameNumber> MouseDownPlaybackRange;

	/** Selection range when the mouse is first pressed down */
	TRange<FFrameNumber> MouseDownSelectionRange;

	/** Range stack */
	TArray<TRange<double>> ViewRangeStack;

	/** Index of mark being hovered */
	int32 HoverMarkIndex = INDEX_NONE;

	/** Index of marked frame range body being hovered */
	int32 HoverMarkedFrameRangeIndex = INDEX_NONE;

	/** Hover indices captured at mouse-down. Mouse moves wipe the live hover state, so the
	 * click handling in OnMouseButtonUp_MouseDragType resolves its target from these. */
	int32 MouseDownHoverMarkIndex = INDEX_NONE;
	int32 MouseDownHoverMarkedFrameRangeIndex = INDEX_NONE;

	/** Index of the marked frame being dragged - a whole mark/range move or an edge resize */
	int32 DragMarkedFrameIndex = INDEX_NONE;

	/** Bounds the active edge drag last wrote, captured at drag start. Each edge drag update compares
	 * these against the mark at DragMarkedFrameIndex to detect the marks changing under a held drag. */
	TRange<FFrameNumber> DragMarkedFrameBounds = TRange<FFrameNumber>::Empty();

	/** Start frames this move drag last wrote per selected mark, compared each update to detect the
	 * marks changing under a held drag */
	TMap<int32, FFrameNumber> DragMarkedFrameStartFrames;

	/** Coalesces mark-drag updates. Diffs route through Accumulate so none are lost to replacement. */
	UE::Sequencer::TDragUpdateCoalescer<FFrameNumber> MarkDragCoalescer;

	/** True while a mark range body drag carries the range's contents. The full view sets it when a
	 * Shift drag crosses its threshold, and HandleDragMark then moves the captured sections and keys
	 * with the mark. The toolable view sets it at a range body press and reads Shift on the first drag
	 * update, where the contents are captured and the drag operation rebuilt around them. */
	bool bDragMarkMovesRangeContents = false;

	/** Cleans up drags abandoned by mouse capture loss or focus loss */
	UE::Sequencer::FAbandonedDragCleanup AbandonedDragCleanup;

	/** True while a mark move drag also carries the selected keys. Captured at drag start from whether
	 * Ctrl or Shift was held or the grabbed mark was already selected, so a plain grab of an unselected
	 * mark moves only marks without the drag having to clear the key selection to achieve it. */
	bool bDragMarkCarriesKeySelection = false;

	/** The keys a mark range body drag carries, captured at drag start by section and channel name so
	 * they survive their channel model being rebuilt mid-drag */
	TArray<TPair<UE::Sequencer::FChannelOwnerIdentity, FKeyHandle>> DragMarkRangeKeys;

	/** The sections a mark range body drag carries, captured at drag start */
	TArray<TWeakObjectPtr<UMovieSceneSection>> DragMarkRangeSections;

	/** When > 0, we should not show context menus */
	int32 ContextMenuSuppression = 0;

	/** If not evaluating, we draw the time box to be yellow and not default */
	bool bIsEvaluating = true;

	friend FContextMenuSuppressor;
};

struct FContextMenuSuppressor
{
	FContextMenuSuppressor(TSharedRef<FSequencerTimeSliderController> InTimeSliderController)
		: TimeSliderController(InTimeSliderController)
	{
		++TimeSliderController->ContextMenuSuppression;
	}
	~FContextMenuSuppressor()
	{
		--TimeSliderController->ContextMenuSuppression;
	}

private:
	FContextMenuSuppressor(const FContextMenuSuppressor&);
	FContextMenuSuppressor& operator=(const FContextMenuSuppressor&);

	TSharedRef<FSequencerTimeSliderController> TimeSliderController;
};
