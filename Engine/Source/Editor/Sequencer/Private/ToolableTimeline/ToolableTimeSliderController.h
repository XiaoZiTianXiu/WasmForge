// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/CursorReply.h"
#include "Input/Reply.h"
#include "ITimeSlider.h"
#include "Layout/Geometry.h"
#include "Misc/FrameValue.h"
#include "MVVM/ViewModelPtr.h"
#include "SequencerSelectedKey.h"
#include "SequencerTimeSliderController.h"
#include "Templates/UniquePtr.h"
#include "TimeSliderArgs.h"
#include "ToolableTimeline/Caches/ToolableTimelineKeyViewCacheState.h"
#include "ToolableTimeline/DragOperations/ToolableTimelineScrubDragOperation.h"
#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimeline/Tools/Factories/IToolableTimelineToolFactory.h"
#include "Widgets/SWidget.h"

class FSequencer;
class FSlateWindowElementList;

namespace UE::Sequencer
{
	class FSequenceModel;
	class FSequencerEditorViewModel;
	class FSequencerSelection;
}

namespace UE::Sequencer::ToolableTimeline
{

class FToolableTimelineBaseTool;
struct FChannelKeyCache;
struct FMouseInputData;
template <typename TKeyCacheType> class FToolableTimelineKeyAndMarkDragOperation;

/**
 * A time slider controller for Sequencer that supports multiple tools and a single active tools.
 */
class FToolableTimeSliderController : public FSequencerTimeSliderController
{
public:
	FToolableTimeSliderController(const FTimeSliderArgs& InTimeSliderArgs, FToolableTimeline& InTimeline);
	virtual ~FToolableTimeSliderController() override;

	FToolableTimeline& GetTimeline() const { return Timeline; }

	//~ Begin ITimeSliderController

	virtual double ComputeHeight() const override;

	virtual int32 OnPaintTimeSlider(const bool bInMirrorLabels
		, const FGeometry& InGeometry
		, const FSlateRect& InCullingRect
		, FSlateWindowElementList& OutDrawElements
		, int32 LayerId
		, const FWidgetStyle& InWidgetStyle
		, const bool bInParentEnabled) const override;
	virtual int32 OnPaintViewArea(const FGeometry& InGeometry
		, const FSlateRect& InCullingRect
		, FSlateWindowElementList& OutDrawElements
		, int32 LayerId
		, bool bInEnabled
		, const FPaintViewAreaArgs& InArgs) const override;

	virtual FReply OnMouseButtonDown(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnTimeSliderMouseButtonDown(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnMouseButtonUp(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnMouseMove(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnMouseButtonDoubleClick(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual FReply OnTimeSliderMouseButtonDoubleClick(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;

	virtual void OnMouseEnter(SWidget& OwnerWidget, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;
	virtual void OnMouseLeave(SWidget& OwnerWidget, const FPointerEvent& InPointerEvent) override;

	virtual FCursorReply OnCursorQuery(const SWidget& OwnerWidget
		, const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) const override;

	virtual FReply OnKeyDown(SWidget& OwnerWidget, const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyUp(SWidget& OwnerWidget, const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	virtual void OnMouseCaptureLost() override;
	virtual void OnFocusLost(SWidget& OwnerWidget, const FFocusEvent& InFocusEvent) override;

	//~ End ITimeSliderController

	//~ Begin FSequencerTimeSliderController

	virtual FScrubberMetrics GetScrubPixelMetrics(const FQualifiedFrameTime& InScrubTime
		, const FScrubRangeToScreen& InRangeToScreen, const float InDilationPixels = 0.f) const override;

	//~ End FSequencerTimeSliderController

	TSharedPtr<FToolableTimelineBaseTool> GetActiveTool() const;

	/** @return The tool holding a live press: the active tool with a mouse-down operation, or the tool still pending threshold activation */
	TSharedPtr<FToolableTimelineBaseTool> GetToolWithMouseDownOperation() const;

	/** Abandons the live press on the active or pending tool, if any */
	void AbandonToolWithMouseDownOperation();

	template<typename TToolType> 
	TSharedPtr<TToolType> ActiveToolAs() const
	{
		return StaticCastSharedPtr<TToolType>(ActiveTool);
	}

	void ActivateTool(const TSharedRef<FToolableTimelineBaseTool>& InTool
		, const FMouseInputData& InMouseInput, const FFrameTime& InInputTickTime);

	/** Closes any active tool */
	void DeactivateTool();

	/** @return Size to draw for a major tick */
	double GetMajorTickDrawSize() const;

	/**
	 * The base timeline area below the marked frame band, which is where the ticks, keys and tools draw.
	 * Mouse handlers receive the full widget geometry, so hit tests have to map into this to line up with the draw.
	 * @return The supplied geometry when there is no band
	 */
	FGeometry GetBaseTimelineGeometry(const FGeometry& InGeometry) const;

	bool IsDragging() const;
	const TOptional<FToolableTimelineScrubDragOperation>& GetScrubDragOperation() const;
	bool IsScrubHandleHidden() const;

	bool GetGridMetrics(const FGeometry& InGeometry, double& OutMajorGridStep, int32& OutMinorDivisions) const;

	bool IsSnapEnabled() const;

	TRange<FFrameNumber> GetScrubWholeFrameRange() const;

	/** @return The range that keys count as inside, with the range end presented as it is drawn */
	TRange<FFrameNumber> GetValidKeyRange() const;

	FFrameTime ComputeMouseFrameTime(const FMouseInputData& InMouseInput, const bool bInCheckSnapping) const;

	void ReinitializeKeyRenderer(const TSet<TWeakViewModelPtr<FChannelModel>>& InWeakViewModels);

	void GetKeysUnderMouse(const FMouseInputData& InMouseInput
		, const FVector2D& InMousePosition, TSet<FSequencerSelectedKey>& OutKeys) const;
	void GetKeysAtPixelX(const FMouseInputData& InMouseInput
		, const float InLocalMousePixelX, TSet<FSequencerSelectedKey>& OutKeys) const;

	bool HasActiveToolKeySelection() const;

	void InvalidateKeyRendererCache();
	void InvalidateKeyRendererKeyData();
	void InvalidateKeyRendererKeyState();

protected:
	static constexpr float FrameAreaPadding = 2.f;
	static constexpr float FrameAreaDoublePadding = FrameAreaPadding * 2.f;

	//~ Begin FSequencerTimeSliderController

	virtual FReply OnMouseMoveImpl(SWidget& OwnerWidget
		, const FGeometry& InGeometry
		, const FPointerEvent& InPointerEvent
		, const bool bInFromTimeSlider) override;

	virtual TSharedPtr<SWidget> OpenContextMenu(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override;

	virtual bool AreRangesDisplayFrameAligned() const override;

	virtual bool ReservesSingleMarkRow() const override;

	virtual bool HasAbandonableDrag() const override;
	virtual void CleanupAbandonedDrag() override;

	//~ End FSequencerTimeSliderController

	FReply TryBeginScrub(const FMouseInputData& InMouseInput);

	/** Start a scrub drag at the mouse position */
	FReply BeginScrubAt(const FMouseInputData& InMouseInput);

	FReply TryBeginMarkDrag(const FMouseInputData& InMouseInput);

	/** Helper Utility Functions */
	TSharedPtr<FSequencerEditorViewModel> GetSequencerViewModel() const;
	TSharedPtr<FSequencerSelection> GetSequencerSelection() const;
	TSharedPtr<FSequenceModel> GetRootSequenceModel() const;

	FFrameTime SnapFrameTimeToDisplayFrame(const FFrameTime& InTickTime) const;

	void ResetInput();
	void EndAnyInProgressTransactionalDrag();

	/** Ends a scrub the caller is about to clear the drag state for. Does nothing when no scrub is in progress */
	void EndAnyInProgressScrub();

	/** True when the mouse capture a live drag needs sits on the event widget or on either timeline input surface. */
	bool HasAnyInputSurfaceMouseCapture(const SWidget& InEventWidget) const;

	/** Shared release handling for a zero-move click on a mark, mark range, or range edge. Requires
	 * ActiveDragTarget to still identify that mark. Selects the mark unless the press already did (a
	 * Ctrl/Shift release on an already-selected mark toggles it off instead), teleports the playhead
	 * to it on a plain click (a Ctrl/Shift click only edits the selection), and ends the drag state. */
	FReply HandleMarkClickRelease(const FKey& InEffectingButton);

	/** @return True if the active tool was deactivated */
	bool TryCloseActiveToolRequest();

	TRange<FFrameNumber> GetPlayheadScrubRange() const;
	bool ShouldUseVirtualScrubCoordinates(const FMouseInputData& InMouseInput
		, const TRange<FFrameNumber>& InScrubRange) const;
	FFrameTime ResolveAndUpdateScrubTime(const FMouseInputData& InMouseInput);

	static TOptional<FFrameTime> GetFirstSelectedHoveredKeyTime(const FToolableTimeline& InTimeline);

	TSharedPtr<IToolableTimelineToolFactory> FindToolFactoryToActivate(const FMouseInputData& InMouseInput
		, const bool bInIsDoubleClick = false);

	bool ShouldBeginPendingToolActivation(const FPointerEvent& InPointerEvent) const;
	void ResetPendingToolActivation();
	void ResetControllerDragTargetForToolOwnership();

	void UpdateScrubHoveredKeys();

	bool HandleScrubReleaseKeySelection(const FMouseInputData& InMouseInput);

	FToolableTimeline& Timeline;

private:
	enum class EResolvedMouseHit : uint8
	{
		None,

		Tool,

		Key,
		Mark,
		Scrubber,

		SelectionStart,
		SelectionEnd,

		PlaybackStart,
		PlaybackEnd,
	};

	struct FResolvedDragTarget
	{
		bool operator==(const FResolvedDragTarget& InOther) const
		{
			return HitType == InOther.HitType
				&& MarkIndex == InOther.MarkIndex
				&& bIsRangeBody == InOther.bIsRangeBody
				&& bIsRangeStartEdge == InOther.bIsRangeStartEdge
				&& bIsRangeEndEdge == InOther.bIsRangeEndEdge;
		}

		bool IsValid() const { return HitType != EResolvedMouseHit::None; }

		bool IsKey() const { return HitType == EResolvedMouseHit::Key; }

		bool IsMark() const { return HitType == EResolvedMouseHit::Mark; }

		bool IsRangeEdge() const { return bIsRangeStartEdge || bIsRangeEndEdge; }

		bool IsRange() const { return bIsRangeBody || IsRangeEdge(); }

		bool IsScrubber() const { return HitType == EResolvedMouseHit::Scrubber; }

		bool IsSelectionRange() const
		{
			return HitType == EResolvedMouseHit::SelectionStart
				|| HitType == EResolvedMouseHit::SelectionEnd;
		}

		bool IsPlaybackRange() const
		{
			return HitType == EResolvedMouseHit::PlaybackStart
				|| HitType == EResolvedMouseHit::PlaybackEnd;
		}

		bool IsTool() const { return HitType == EResolvedMouseHit::Tool; }

		bool IsResizeTarget() const
		{
			return IsMark() || IsSelectionRange() || IsPlaybackRange();
		}

		bool IsControllerOwned() const
		{
			return bToolHasPriorityHit ? false : (IsResizeTarget() || IsScrubber());
		}

		EResolvedMouseHit HitType = EResolvedMouseHit::None;

		int32 MarkIndex = INDEX_NONE;

		TSet<FSequencerSelectedKey> HoveredKeys;

		bool bToolHasPriorityHit = false;
		bool bToolBlocksContent = false;
		bool bHoveredKeysFromPixelFallback = false;
		bool bIsRangeBody = false;
		bool bIsRangeStartEdge = false;
		bool bIsRangeEndEdge = false;
	};

	FResolvedDragTarget ResolveDragTarget(const FMouseInputData& InMouseInput
		, const bool bInFromTimeSlider, const bool bUseMouseDownPosition) const;

	/** Marked frame band row count for the current frame. GetMarkedFrameBandRowCount rebuilds the band's row
	 * layout, and the hit tests that map into the base timeline geometry run it once per lattice button, anchor
	 * and range test on every mouse move. */
	int32 GetMarkedFrameBandRowCountThisFrame() const;

	TSharedPtr<IToolableTimelineToolFactory> PendingToolFactory;
	TSharedPtr<FToolableTimelineBaseTool> PendingTool;

	TSharedPtr<FToolableTimelineBaseTool> ActiveTool;

	/** Hit targets for hovering and drag. */
	TOptional<FResolvedDragTarget> HoverTarget;
	TOptional<FResolvedDragTarget> ActiveDragTarget;
	TOptional<FFrameTime> LastCommittedScrubTime;

	TOptional<FToolableTimelineScrubDragOperation> ScrubDragOperation;
	TUniquePtr<FToolableTimelineKeyAndMarkDragOperation<FChannelKeyCache>> KeyAndMarkDragOperation;

	bool bHideScrubHandle = false;

	/** True while the mouse-down selected the pressed mark, so the release toggle skips this press */
	bool bMarkSelectedOnMouseDown = false;

	FKeyRenderer KeyRenderer;
	mutable TOptional<FToolableTimelineKeyViewCacheState> KeyRendererCache;
	mutable EViewDependentCacheFlags KeyRendererInvalidationFlags = EViewDependentCacheFlags::None;

	/** Row count the band packed this frame, shared by every GetMarkedFrameBandRowCountThisFrame caller so the pack runs once a frame */
	mutable TFrameValue<int32> CachedMarkedFrameBandRowCount;
};

} // namespace UE::Sequencer::ToolableTimeline
