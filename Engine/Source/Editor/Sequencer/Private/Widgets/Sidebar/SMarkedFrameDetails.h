// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EventHandlers/ISequenceDataEventHandler.h"
#include "IDetailCustomization.h"
#include "Misc/Attribute.h"
#include "Misc/NotifyHook.h"
#include "MovieSceneMarkedFrame.h"
#include "MovieSceneSequenceID.h"
#include "SequencerMarkedFrameHelper.h"
#include "Styling/SlateTypes.h"
#include "Templates/Function.h"
#include "Widgets/Input/NumericTypeInterface.h"
#include "Widgets/SCompoundWidget.h"

class FDetailWidgetRow;
class FSequencer;
class FStructOnScope;
class IDetailCategoryBuilder;
class IDetailLayoutBuilder;
class IDetailPropertyRow;
class IPropertyHandle;
class IStructureDetailsView;
class SEditableTextBox;
class SWidget;
class SWindow;
class UMovieScene;
enum class EMovieSceneDataChangeType;
struct FPropertyChangedEvent;

namespace UE::Sequencer
{

/** Which host the marked frame details panel is laid out for. Edits are written to the MovieScene immediately in both. */
enum class EMarkedFrameDetailsLayout : uint8
{
	/** Frame-range-first property ordering with the collapsible category header. (Used by the sidebar) */
	Sidebar,
	/** Label-first property ordering with a focusable label box and no category header. (Used by the edit mark dialog) */
	Dialog
};

/**
 * Property panel for a marked frame, shared by the sidebar and the pop-out edit dialog. Both edit the
 * MovieScene's marked frame live. The layout selects the property ordering, whether the category header
 * shows, and whether the Label is a plain property row (sidebar) or a focusable text box (dialog).
 */
class SMarkedFrameDetails : public SCompoundWidget, public FNotifyHook, public UE::MovieScene::ISequenceDataEventHandler
{
public:
	SLATE_BEGIN_ARGS(SMarkedFrameDetails)
		: _Layout(EMarkedFrameDetailsLayout::Sidebar)
		, _AutoFocusLabel(true)
	{}
		/** Sidebar vs dialog presentation. Edits write to the MovieScene immediately in both. */
		SLATE_ARGUMENT(EMarkedFrameDetailsLayout, Layout)
		/** Fired when the edited mark no longer exists (deleted, or removed by undo), so a host window can close */
		SLATE_EVENT(FSimpleDelegate, OnMarkedFrameRemoved)
		/** Fired only in the dialog layout when the Label or Comment field is committed with Enter or reverted with
		 * Escape, so the host can move focus out of the box (close on the second Enter or Escape) */
		SLATE_EVENT(FSimpleDelegate, OnTextCommittedViaEnter)
		/** Fired only in the dialog layout when a frame spinbox commits via Enter, so the host can recover keyboard focus */
		SLATE_EVENT(FSimpleDelegate, OnFrameCommittedViaEnter)
		/** In the dialog layout, focus and select the Label box once the window lays out. Off for retargets,
		 * where stealing keyboard focus from the timeline would be disruptive. */
		SLATE_ARGUMENT(bool, AutoFocusLabel)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const int32 InMarkedFrameIndex, const TWeakPtr<FSequencer>& InWeakSequencer);

	virtual ~SMarkedFrameDetails() override;

	//~ Begin FNotifyHook
	virtual void NotifyPreChange(FProperty* const InProperty) override;
	virtual void NotifyPreChange(FEditPropertyChain* const InProperty) override;
	virtual void NotifyPostChange(const FPropertyChangedEvent& InPropertyChangedEvent, FProperty* const InProperty) override;
	virtual void NotifyPostChange(const FPropertyChangedEvent& InPropertyChangedEvent, FEditPropertyChain* const InProperty) override;
	//~ End FNotifyHook

	//~ Begin ISequenceDataEventHandler
	virtual void OnMarkedFrameAdded(const FMovieSceneMarkedFrame& InAddedMarkedFrame, const int32 InMarkIndex) override;
	virtual void OnMarkedFrameRemoved(const FMovieSceneMarkedFrame& InRemovedMarkedFrame, const int32 InMarkIndex) override;
	virtual void OnMarkedFrameChanged(const FMovieSceneMarkedFrame& InPreEditMarkedFrame, const FMovieSceneMarkedFrame& InPostEditMarkedFrame, const int32 InMarkIndex) override;
	virtual void OnMarkedFramesSorted() override;
	//~ End ISequenceDataEventHandler

	//~ Begin SWidget
	virtual void Tick(const FGeometry& InGeometry, const double InCurrentTime, const float InDeltaTime) override;
	//~ End SWidget

	bool CanEditMarkedFrame() const;

	/** As CanEditMarkedFrame but ignores the marks lock, which only disables the frame rows */
	bool CanEditMarkedFrameIgnoringLock() const;

	/** True when the edited marked frame currently spans a range (Start != End) */
	bool IsRange() const;

	/** Index of the marked frame this panel currently edits, kept current across sorts and re-resolves */
	int32 GetMarkedFrameIndex() const;

private:
	/** Generic-layout customization that lays out the marked frame for the structure details view */
	class FMarkedFrameRootDetailsCustomization : public IDetailCustomization
	{
	public:
		FMarkedFrameRootDetailsCustomization(const TSharedRef<SMarkedFrameDetails>& InOwner);

		//~ Begin IDetailCustomization
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
		//~ End IDetailCustomization

	private:
		TWeakPtr<SMarkedFrameDetails> WeakOwner;
	};

	TSharedRef<IDetailCustomization> MakeDetailsCustomization();

	void CustomizeMarkedFrameDetails(IDetailLayoutBuilder& InDetailBuilder);

	FDetailWidgetRow& AddWidgetRow(IDetailCategoryBuilder& InCategoryBuilder, const TSharedRef<SWidget>& InNameWidget, const TSharedRef<SWidget>& InValueWidget, const TSharedPtr<SWidget>& InExtensionWidget = nullptr);
	void AddStartFrameRow(IDetailCategoryBuilder& InCategoryBuilder);
	void AddEndFrameRow(IDetailCategoryBuilder& InCategoryBuilder);

	/** Re-host a stock property row's own widgets so its value widget fills the column like the custom rows */
	void AddFillWidthProperty(IDetailPropertyRow& InPropertyRow);

	/** Plain detail-font text label for a custom row's name column */
	static TSharedRef<SWidget> MakeRowLabel(const FText& InText, const TAttribute<FText>& InToolTipText = TAttribute<FText>());

	/** Explains that the marks lock disables the frame rows. Empty unless disabled by the lock alone. */
	FText GetFrameRowToolTipText() const;

	/** Build the focusable text box the dialog layout uses for its string properties, wired into the Enter-to-close flow */
	TSharedRef<SEditableTextBox> MakeTextInput(FString FMovieSceneMarkedFrame::* const InTextProperty);
	TSharedRef<SWidget> MakeStartFrameInput();
	TSharedRef<SWidget> MakeEndFrameInput();
	/** "End Frame" label followed by a checkbox that toggles between a single-frame mark and a range */
	TSharedRef<SWidget> MakeEndFrameLabel();

	/** Build the frame spinbox shared by the Start/End rows. InApplyFrame receives (frame, bCreateTransaction, bAllowStructureRefresh). */
	TSharedRef<SWidget> MakeFrameInput(const TAttribute<bool>& InIsEnabled
		, TFunction<double()> InGetValue
		, TFunction<void(const FFrameNumber, const bool, const bool)> InApplyFrame);

	/** Button for a Start/End frame row's extension slot that sets the frame to the playhead's current frame */
	TSharedRef<SWidget> MakeSetToPlayheadButton(const TAttribute<bool>& InIsEnabled
		, const FText& InToolTipText
		, TFunction<void(const FFrameNumber)> InApplyFrame);

#if WITH_EDITORONLY_DATA

	/**
	 * Custom Color row. The default FLinearColor row never updates until the color picker closes
	 * (structure details views report DontUpdateValueWhileEditing() = true), which makes the stock
	 * color customization defer the value until then. This row opens a picker that commits on each
	 * gesture's mouse-up instead, so the timeline previews the color as it is picked.
	 */
	void AddCustomColorRow(IDetailCategoryBuilder& InCategoryBuilder);

	/** True when the custom color differs from the struct default, showing the color row's reset-to-default arrow */
	bool IsCustomColorNonDefault(const TSharedPtr<IPropertyHandle> InPropertyHandle) const;

	/** Resets the custom color to the struct default through the property handle */
	void ResetCustomColorToDefault(const TSharedPtr<IPropertyHandle> InPropertyHandle);

	FLinearColor GetCustomColorValue() const;
	FReply OnCustomColorMouseDown(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent);
	void OnCustomColorPicked(const FLinearColor InNewColor);
	void OnCustomColorPickerCancelled(const FLinearColor InOriginalColor);
	void OnCustomColorPickerClosed(const TSharedRef<SWindow>& InWindow);

	/** When "Use Custom Color" is newly enabled and no color was picked yet, default it to an unused preset color */
	void ApplyDefaultCustomColorOnEnable(const FName InChangedPropertyName);

#endif

	/** The marked frame memory the property grid and custom rows edit, kept in sync with the mark in the MovieScene */
	FMovieSceneMarkedFrame* GetEditedMarkedFramePtr() const;

	/** Re-resolve MarkedFrameIndex after any data change. Anything can reorder the marked frame array while
	 * this panel is alive (adds, deletes, drags of other marks, undo), so the index is re-found by content. */
	void HandleMovieSceneDataChanged(const EMovieSceneDataChangeType InDataChangeType);

	/** Undo/redo restores the marked frame array without a data-changed notify (FSequencer::PostUndo only broadcasts
	 * OnActivateSequence), so run the same re-resolve on that event or this panel keeps editing its pre-undo index */
	void HandleActivateSequence(FMovieSceneSequenceIDRef InSequenceID);

	double GetFrameValue(const bool bInEndFrame) const;
	double GetStartFrameValue() const;
	double GetEndFrameValue() const;

	/** Same labels in both transaction sites so one edit reads the same in undo regardless of input */
	static FText GetEditTransactionText(const bool bInRange);

	/** Shared write path that opens a transaction, applies InMutateMarkedFrame to a copy of the edited
	 * mark, writes it back by index, then refreshes derived state */
	void ApplyFrameEditLive(TFunctionRef<void(FMovieSceneMarkedFrame&)> InMutateMarkedFrame, const bool bInCreateTransaction, const bool bInAllowStructureRefresh);

	/** Select the edited mark at its current index. Deferred during slider drags because a selection change rebuilds the sidebar. */
	void SyncSelectionToMarkedFrameIndex();

	/** Apply a new start frame to the edited marked frame, committing to the MovieScene */
	void ApplyStartFrame(const FFrameNumber InNewStart, const bool bInKeepSingleFrameMark, const bool bInCreateTransaction, const bool bInAllowStructureRefresh);
	void ApplyEndFrame(const FFrameNumber InNewEnd, const bool bInCreateTransaction, const bool bInAllowStructureRefresh);

	double GetFrameInputDelta() const;

	/** Arm TrailingDragFrameToIgnore with the frame the drag's queued spin commit will deliver */
	void ArmTrailingDragCommitFilter(const double InRawSpinBoxValue);

	/** Minimum width a slider drag may shrink a mark range to, which is one display frame, matching timeline edge drags */
	FFrameNumber GetMinMarkRangeLength() const;

	void OnBeginFrameSliderMovement();

	/** Cancel a frame slider transaction that changed nothing net, or end a real one, then clear the
	 * slider transaction state. An unset frame skips the comparison and ends unconditionally, for
	 * close-outs where the dragged spinbox's getter is already gone. */
	void CloseFrameSliderTransaction(const TOptional<FFrameNumber>& InAppliedFrame);

	/** Toggle this marked frame between a single-frame mark and a range as the End Frame checkbox changes */
	void OnEndFrameEnabledChanged(const ECheckBoxState InCheckState);

	void OnTextPropertyCommitted(FString FMovieSceneMarkedFrame::* const InTextProperty, const FText& InText, const ETextCommit::Type InCommitType);

	/** In the dialog layout, focus and select the Label box once the window can take focus */
	EActiveTimerReturnType FocusLabelTextBox(const double InCurrentTime, const float InDeltaTime);

	/** Update bIsRange, re-running the details customization when the kind flips so the sidebar's
	 * category header follows. Deferred a tick because flips originate inside widget callbacks. */
	void SetIsRange(const bool bInIsRange);

	EActiveTimerReturnType HandleDeferredDetailsViewRefresh(const double InCurrentTime, const float InDeltaTime);

	/** Refresh the owned struct copy that backs the property grid from the live marked frame in the MovieScene */
	void SyncStructDataFromMovieScene();

	/** Write the property-grid edits held in the owned struct copy back to the marked frame in the MovieScene */
	void WriteStructDataToMovieScene();

	EMarkedFrameDetailsLayout Layout = EMarkedFrameDetailsLayout::Sidebar;

	FSimpleDelegate OnMarkedFrameRemovedDelegate;
	FSimpleDelegate OnTextCommittedViaEnter;
	FSimpleDelegate OnFrameCommittedViaEnter;

	/** Keeps the backing copy following external by-index edits to this panel's mark (e.g. timeline drags while
	 * the edit dialog is open), so HandleMovieSceneDataChanged can still find the mark by content. Unlinks itself
	 * on destruction. */
	MovieScene::TNonIntrusiveEventHandler<ISequenceDataEventHandler> MarkedFrameEventHandler;

	/** Handle for the Sequencer data-changed subscription driving HandleMovieSceneDataChanged, removed on destruction */
	FDelegateHandle DataChangedHandle;

	/** Handle for the sequence-activated subscription driving HandleActivateSequence, removed on destruction */
	FDelegateHandle ActivateSequenceHandle;

	TWeakObjectPtr<UMovieScene> WeakMovieSceneToModify;
	TWeakPtr<FSequencer> WeakSequencer;

	TSharedPtr<INumericTypeInterface<double>> NumericTypeInterface;
	int32 MarkedFrameIndex = INDEX_NONE;
	bool bIsRange = false;

	/** True while a details view refresh is queued by SetIsRange, so repeated flips queue only one */
	bool bPendingDetailsViewRefresh = false;

	/** Marked frame count at the last data change, telling a deletion (count shrank) apart from an undo rewrite */
	int32 LastMarkedFrameCount = 0;

	/** True once the followed mark's deletion was reported, so a later event for the same delete does not
	 * see an already-updated LastMarkedFrameCount and mistake the deletion for an undo rewrite */
	bool bMarkRemovalReported = false;

	TSharedPtr<IStructureDetailsView> DetailsView;

	/** The marked frame that backs the property grid, an owned copy kept in sync with the mark in the
	 * MovieScene (the array can reallocate as marks are added/removed, so no pointer into it is held) */
	TSharedPtr<FStructOnScope> StructData;

	/** The focusable Label input, used only in the dialog layout */
	TSharedPtr<SEditableTextBox> LabelTextBox;

	bool bIsInFrameSliderTransaction = false;

	/** Captured when a frame slider drag begins. See FMarkedFrameDragState. */
	FMarkedFrameDragState FrameSliderDragState;

	/** Getter of the spinbox whose slider drag is in flight, captured at drag begin so the Tick
	 * capture-lost path can compare the drag's final applied value like OnEndSliderMovement */
	TFunction<double()> ActiveFrameSliderGetValue;

	/** Transaction index returned by the batched frame slider drag's BeginTransaction, used to cancel net-zero drags */
	int32 FrameSliderTransactionIndex = INDEX_NONE;

	/** True while a Start/End spinbox slider drag is in flight. Slider edits apply every tick and re-read
	 * the opposite bound from the previous tick's result, so they clamp at that bound instead of letting
	 * SetRange's swap compound across ticks. Typed commits keep the one-shot swap. */
	bool bIsInFrameSliderMovement = false;

	/** True when the current slider movement began with the left mouse button down. The Tick safety net
	 * only applies to those. Keyboard spins hold no mouse capture and always deliver OnEndSliderMovement. */
	bool bFrameSliderMovementFromMouseDrag = false;

	/** True between a typed or arrow-key commit and the OnValueChanged echo SSpinBox fires after it,
	 * so the commit is not applied twice. An aborted press commits with no echo, so
	 * OnEndSliderMovement clears a stale flag. */
	bool bIgnoreNextFrameValueChanged = false;

	/** Armed at every slider drag end, because the spinbox can deliver one queued drag-move commit on the
	 * next tick, which must not apply through the typed path. Valid only through the frame after arming. */
	TOptional<FFrameNumber> TrailingDragFrameToIgnore;

	/** GFrameCounter value when TrailingDragFrameToIgnore was armed */
	uint64 TrailingDragFilterArmedFrame = 0;

	/** Armed by the Tick capture-lost close, which cannot read the spinbox's raw value, so the filter
	 * drops the next spin commit by timing instead of by value. Valid only through the frame after arming. */
	bool bTrailingDragFilterDropsAnyValue = false;

	/** Selected mark indices carried across a slider drag. Selection updates are deferred while dragging
	 * (see ApplyFrameEditLive), so the live selection goes stale the moment an edit re-sorts the marked
	 * frame array. This list is captured at drag start, remapped through every sort, and applied at drag end. */
	TArray<int32> DeferredDragSelection;

#if WITH_EDITORONLY_DATA
	/** Property handle for CustomColor. Picker changes commit through it so the notify hook applies them. */
	TSharedPtr<IPropertyHandle> CustomColorPropertyHandle;

	/** Color at picker open, restored when the picker is cancelled */
	FLinearColor PrePickerCustomColor = FLinearColor::White;

	/** Index of the transaction spanning the picker session, unset when none is open */
	TOptional<int32> ColorPickerTransactionIndex;

	/** True once the picker session was cancelled, so the window-closed callback skips the final commit */
	bool bColorPickerCancelled = false;

	/** True while a picker opened from the color row is up. Cleared by the window-closed callback. */
	bool bColorPickerOpen = false;
#endif
};

} // namespace UE::Sequencer
