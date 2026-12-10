// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Extensions/IInTimeExtension.h"
#include "MVVM/Extensions/IRenameableExtension.h"
#include "MVVM/ICastable.h"
#include "NavigationToolItem.h"
#include "Templates/Function.h"

#define UE_API SEQUENCENAVIGATOR_API

class SWidget;
class UMovieScene;
struct FMovieSceneMarkedFrame;

namespace UE::SequenceNavigator
{

class FNavigationToolSequence;

/**
 * Navigation Tool Item representing a sequence marker
 */
class FNavigationToolMarker
	: public FNavigationToolItem
	, public Sequencer::IRenameableExtension
	, public IInTimeExtension
{
public:
	UE_SEQUENCER_DECLARE_CASTABLE_API(UE_API, FNavigationToolMarker
		, FNavigationToolItem
		, Sequencer::IRenameableExtension
		, IInTimeExtension)

	UE_API FNavigationToolMarker(INavigationTool& InTool
		, const FNavigationToolViewModelPtr& InParentItem
		, const TSharedPtr<FNavigationToolSequence>& InParentSequenceItem
		, const int32 InMarkedFrameIndex);

	//~ Begin INavigationToolItem

	UE_API virtual bool IsItemValid() const override;
	UE_API virtual bool IsAllowedInTool() const override;

	UE_API virtual ENavigationToolItemViewMode GetSupportedViewModes(const INavigationToolView& InToolView) const override;

	UE_API virtual FText GetDisplayName() const override;
	UE_API virtual FText GetClassName() const override;
	UE_API virtual FSlateIcon GetIcon() const override;
	UE_API virtual const FSlateBrush* GetIconBrush() const override;
	UE_API virtual FSlateColor GetIconColor() const override;
	UE_API virtual FText GetIconTooltipText() const override;

	UE_API virtual bool IsSelected(const FNavigationToolScopedSelection& InSelection) const override;
	UE_API virtual void Select(FNavigationToolScopedSelection& InSelection) const override;
	UE_API virtual void OnSelect() override;
	UE_API virtual void OnDoubleClick() override;

	UE_API virtual bool CanDelete() const override;
	UE_API virtual bool Delete() override;

	UE_API virtual bool IsReadOnly() const override;

	//~ End INavigationToolItem

	//~ Begin IRenameableExtension
	UE_API virtual bool CanRename() const override;
	UE_API virtual void Rename(const FText& InNewName) override;
	//~ End IRenameableExtension

	//~ Begin IInTimeExtension
	UE_API virtual FFrameNumber GetInTime() const override;
	UE_API virtual void SetInTime(const FFrameNumber& InTime) override;
	//~ End IInTimeExtension

	//~ Begin IColorExtension
	// The base item resolves these against the tool's item color map. Marks resolve them against the
	// marked frame's own color data instead.
	UE_API virtual TOptional<FColor> GetColor() const override;
	UE_API virtual void SetColor(const TOptional<FColor>& InColor) override;
	//~ End IColorExtension

	UE_API int32 GetMarkedFrameIndex() const;

	/** Brackets an In/Out column gesture (slider drag or keyboard spin). While in progress,
	 * ModifyMarkedFrame defers the re-key and structural rebuild that would destroy the editing
	 * widget mid-gesture. EndInteractiveEdit flushes them. */
	UE_API void BeginInteractiveEdit(const TSharedPtr<SWidget>& InOwnerWidget);
	UE_API void EndInteractiveEdit();

	/** True while the parent scene allows marked frame edits (not read-only, marks not locked) */
	UE_API bool CanEditMarkedFrame() const;

	/** As CanEditMarkedFrame but ignores the marks lock, which only blocks frame moves */
	UE_API bool CanEditMarkedFrameIgnoringLock() const;

	UE_API FMovieSceneMarkedFrame* GetMarkedFrame() const;

	UE_API UMovieSceneSequence* GetParentSequence() const;

	/** The mark's custom color when it overrides the shared settings color, unset otherwise */
	TOptional<FLinearColor> GetCustomColor() const;

protected:
	//~ Begin INavigationToolItem
	UE_API virtual FNavigationToolItemId CalculateItemId() const override;
	//~ End INavigationToolItem

	/** Item ID prefix segment. CalculateItemId appends the marked frame index to it. */
	UE_API virtual FString GetItemIdPrefix() const;

	UE_API UMovieScene* GetParentMovieScene() const;

	/** The shared settings color that marks without a custom color track */
	TOptional<FColor> GetSettingsMarkColor() const;

	/** The shared settings color as authored, before sRGB conversion */
	TOptional<FLinearColor> GetSettingsMarkedFrameColor() const;

	/**
	 * Applies an edit to this item's marked frame inside a transaction, restores marked-frame ordering,
	 * follows the edited frame to its new index, and notifies Sequencer
	 */
	void ModifyMarkedFrame(const FText& InTransactionText, const TFunctionRef<void(FMovieSceneMarkedFrame&)>& InMutate);

	/** Shared SetInTime/SetOutTime preamble. Skips the edit when InTime equals InCurrentTime, fetches
	 * the parent movie scene and the slider clamp state, then applies InMutate inside a transaction. */
	void ModifyMarkedFrameTime(const FFrameNumber& InTime, const FFrameNumber InCurrentTime
		, const FText& InTransactionText, const TFunctionRef<void(FMovieSceneMarkedFrame&, bool, FFrameNumber)>& InMutate);

	/** Ends an interactive edit whose opening widget died without its EndInteractiveEdit, flushing the
	 * deferred re-key and rebuild (see BeginInteractiveEdit). Also ends a mouse-drag bracket whose drag
	 * died with the widget alive, because a capture loss skips OnEndSliderMovement. */
	void HealStuckInteractiveEdit();

	/** Set only during an interactive gesture (slider drag or keyboard spin), so the In/Out setters
	 * clamp at the minimum range length and the range cannot collapse mid-gesture, matching the
	 * sidebar spinboxes. Unset for typed commits, which pass through so SetRange's documented
	 * one-shot swap applies. */
	TOptional<FFrameNumber> GetSliderClampMinRangeLength(const UMovieScene& InMovieScene) const;

	static FName GetMarkIconName(const FMovieSceneMarkedFrame* const InMarkedFrame);

	Sequencer::TWeakViewModelPtr<FNavigationToolSequence> WeakParentSequenceItem;

	int32 MarkedFrameIndex = INDEX_NONE;

	/** The gesture kind holding the interactive edit bracket. Recorded at BeginInteractiveEdit because
	 * Slate offers no way to ask afterward whether the gesture was a drag or a keyboard spin. */
	enum class EInteractiveEditState : uint8
	{
		None,
		MouseDrag,
		KeyboardSpin
	};

	EInteractiveEditState InteractiveEditState = EInteractiveEditState::None;
	bool bPendingInteractiveRekey = false;

	/** The widget driving the interactive edit, so a bracket whose widget died can be healed without
	 * mistaking mouseless gestures (keyboard spins) for stuck brackets */
	TWeakPtr<SWidget> InteractiveEditOwnerWidget;
};

} // namespace UE::SequenceNavigator

#undef UE_API
