// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "SequencerCurveEditorObject.generated.h"

#define UE_API SEQUENCERSCRIPTINGEDITOR_API


class ISequencer;
class ULevelSequence;
class FCurveEditor;
struct FMovieSceneChannel;
class UMovieSceneSection;
struct FCurveModelID;
struct FCurveEditorTreeItemID;
class UCurveEditorFilterBase;

USTRUCT(BlueprintType)
struct FSequencerChannelProxy
{
	GENERATED_BODY()

	FSequencerChannelProxy()
		: Section(nullptr)
	{}

	FSequencerChannelProxy(const FName& InChannelName, UMovieSceneSection* InSection)
		: ChannelName(InChannelName)
		, Section(InSection)
	{}

	UPROPERTY(BlueprintReadWrite, Category = Channel)
	FName ChannelName;

	UPROPERTY(BlueprintReadWrite, Category = Channel)
	TObjectPtr<UMovieSceneSection> Section;
};

/** How the Curve Editor lays out the curves it shows */
UENUM(meta = (PythonType))
enum class ESequencerCurveEditorViewMode : uint8
{
	/** Curves overlap on one proportionally scaled value axis */
	Absolute,
	/** Each curve has its own graph with its values normalized to [-1, 1] */
	Stacked,
	/** Curves overlap, each with its values normalized to [-1, 1] */
	Normalized,
};


/*
* Class to hold sequencer curve editor functions
*/
UCLASS(MinimalAPI)
class USequencerCurveEditorObject : public UObject
{
public:

	GENERATED_BODY()

public:
	/** Open curve editor*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API void OpenCurveEditor();

	UFUNCTION(BlueprintPure, Category = "Sequencer Curve Editor")
	/** Is curve editor open*/
	UE_API bool IsCurveEditorOpen() const;

	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	/** Close curve editor*/
	UE_API void CloseCurveEditor();

	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API void ApplyFilter(UCurveEditorFilterBase* Filter);

	/**
	 * Apply a filter the caller has already initialized against this Curve Editor. ApplyFilter initializes the filter
	 * itself, which can reset settings the caller set after initializing it.
	 */
	UE_API void ApplyInitializedFilter(UCurveEditorFilterBase* const InFilter);

public:

	/** Gets the channel with selected keys */
	UFUNCTION(BlueprintPure, Category = "Sequencer Curve Editor")
	UE_API TArray<FSequencerChannelProxy> GetChannelsWithSelectedKeys();

	/** Gets the selected keys with this channel */
	UFUNCTION(BlueprintPure, Category = "Sequencer Curve Editor")
	UE_API TArray<int32> GetSelectedKeys(const FSequencerChannelProxy& ChannelProxy);

	/** Show curve  */
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API void ShowCurve(const FSequencerChannelProxy& Channel, bool bShowCurve);

	/** Is the curve displayed*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API bool IsCurveShown(const FSequencerChannelProxy& Channel);

	/** Select keys. Indices outside the channel's keys are ignored. */
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API void SelectKeys(const FSequencerChannelProxy& Channel, const TArray<int32>& Indices);

	/** Empties the current key selection, including a curve left selected with no keys once an apply has replaced
	 * them. A selected tree row stays selected. */
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API void EmptySelection();

	/** Set how the Curve Editor lays out its curves. The panel holds the mode whether or not the Curve Editor is open
	 * and applies it when it next updates. Raises when the Sequencer is gone. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetViewMode(const ESequencerCurveEditorViewMode ViewMode);

	/** Get how the Curve Editor lays out its curves. Raises when the Sequencer is gone or the panel holds a custom view mode. */
	UFUNCTION(meta = (PythonCallable))
	UE_API ESequencerCurveEditorViewMode GetViewMode() const;

	/** Frame the open Curve Editor on the Sequencer time bounds and the values of every curve shown. Raises when the Sequencer is gone or the Curve Editor is closed. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void FrameAll();

	/** Frame the keys selected in the open Curve Editor. Raises when the Sequencer is gone, the Curve Editor is closed
	 * or no keys are selected. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void FrameSelection();

	/** Store a copy of the curves selected in the tree or with selected keys in the open Curve Editor, replacing any
	 * buffered curve of the same name. Raises when the Sequencer is gone, the Curve Editor is closed, no curves are
	 * selected, a selected curve no longer exists, a selected curve's owner isn't readable, a selected curve doesn't
	 * support buffering, or two selected curves share a name. Buffering keeps one curve per name. That name is the
	 * curve's full one, made of its binding, track and channel names, so the same channel of two sections on one track
	 * shares it. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void BufferCurves();

	/** Apply the buffered curves onto the curves selected in the tree or with selected keys in the open Curve Editor,
	 * matching by full name. Only when no selected curve matches by name does it fall back to a 1:1 match, and only
	 * when the selection and the buffer hold the same number of curves. Raises when the Sequencer is gone, the Curve
	 * Editor is closed, no curves are selected, there are no buffered curves, a selected curve no longer exists, a
	 * selected curve's owner isn't writable, a selected curve doesn't support buffering or is read-only, no buffered
	 * curve could be matched to the selection, or only some of the selected curves matched one. A bounded section
	 * grows to cover the keys applied to its curves when its track expands sections to their keys, and a section
	 * channel keeps its default value. An applied cubic key, or a constant key that follows one, takes the buffered
	 * tangents as set by hand, so one that was in an automatic tangent mode becomes RCTM_User, as with the Curve
	 * Editor's own command. A constant key is applied without the weight of its arrive tangent. The buffer is not
	 * emptied until the Sequencer closes, so check GetNumBufferedCurves before relying on the 1:1 fallback. It pairs
	 * curves in no defined order, so use it for one curve at a time. A buffer that holds more than one curve cannot
	 * pair one curve through it, and a reopened Sequencer starts with an empty one. Curves whose full names do not
	 * match pair only through it. A curve stays selected after its selected keys are replaced. EmptySelection
	 * deselects it unless its tree row is selected. A partial match raises after the matched curves were applied. When
	 * a caller's own transaction has already changed a curve of the same section in the Curve Editor, undoing it
	 * restores the keys, but can leave the section at the range the apply grew it to and overwrite the channel's
	 * default value. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void ApplyBufferedCurves();

	/** Apply the buffered curves onto the curves selected in the tree or with selected keys in the open Curve Editor,
	 * like ApplyBufferedCurves, and also store each selected curve's pre-apply values back into the buffer it was
	 * matched to. When several selected curves match one buffered curve, it keeps the values of just one of them, and
	 * which one is not defined. Raises under the same conditions as ApplyBufferedCurves. Undo restores the curves but
	 * leaves the buffer as the swap left it, since the buffer is not part of the undo history. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SwapBufferedCurves();

	/** Return the number of buffered curves. Raises when the Sequencer is gone. */
	UFUNCTION(meta = (PythonCallable))
	UE_API int32 GetNumBufferedCurves() const;

	/** Pin or unpin a channel's curve in the open Curve Editor tree, as the tree's pin button does on the channel's row. The row
	 * holds the channel for every section on that track row, so all of them are pinned or unpinned. A pinned curve stays shown when
	 * its row is not selected; unpinning also deselects the row. Raises when the Sequencer is gone, the Curve Editor is closed, or
	 * the channel has no Curve Editor tree row or no curve to pin. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void PinCurve(const FSequencerChannelProxy& Channel, bool bPin);

	/** Whether a channel's curve is pinned in the Curve Editor. Raises when the Sequencer is gone. */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsCurvePinned(const FSequencerChannelProxy& Channel);

	/** The Sequencer channels whose curves are pinned in the Curve Editor. Raises when the Sequencer is gone. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FSequencerChannelProxy> GetPinnedChannels() const;

	/** Expand every item in the open Curve Editor tree. Raises when the Sequencer is gone or the Curve Editor is closed. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void ExpandAllNodes();

	/** Collapse every item in the open Curve Editor tree. Raises when the Sequencer is gone or the Curve Editor is closed. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void CollapseAllNodes();

	/** Sort the items of the open Curve Editor tree, as its Sort command does. Raises when the Sequencer is gone or the Curve Editor is closed. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SortAllNodes();

public:

	/** Get if a custom color for specified channel idendified by it's class and identifier exists */
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API bool HasCustomColorForChannel(UClass* Class, const FString& Identifier);

	/** Get custom color for specified channel idendified by it's class and identifier,if none exists will return white*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API FLinearColor GetCustomColorForChannel(UClass* Class, const FString& Identifier);

	/** Set Custom Color for specified channel idendified by it's class and identifier. This will be stored in editor user preferences.*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API void SetCustomColorForChannel(UClass* Class, const FString& Identifier, const FLinearColor& NewColor);

	/** Set Custom Color for specified channels idendified by it's class and identifiers. This will be stored in editor user preferences.*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API void SetCustomColorForChannels(UClass* Class, const TArray<FString>& Identifiers, const TArray<FLinearColor>& NewColors);

	/** Set Random Colors for specified channels idendified by it's class and identifiers. This will be stored in editor user preferences.*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API void SetRandomColorForChannels(UClass* Class, const TArray<FString>& Identifiers);

	/** Delete for specified channel idendified by it's class and identifier.*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer Curve Editor")
	UE_API void DeleteColorForChannels(UClass* Class, const FString& Identifier);

public:

	/** Binds this object to the Sequencer its functions act on */
	UE_API void SetSequencer(TSharedPtr<ISequencer>& InSequencer);

public:

	/**
	 * Utility function to get curve, if it exists,  from a section and a name
	 */
	UE_API TOptional<FCurveModelID> GetCurve(UMovieSceneSection* InSection, const FName& InName);

	/**
	Utility function to get curve editor
	*/
	UE_API TSharedPtr<FCurveEditor> GetCurveEditor() const;

private:
	/**
	 * The curve editor behind CurrentSequencer, which always has a panel. Raises and returns null when the Sequencer
	 * is gone, when it has no curve editor, or when bInRequireOpen is set and the curve editor is closed.
	 */
	TSharedPtr<FCurveEditor> GetCurveEditorOrRaise(const TCHAR* InOperation, bool bInRequireOpen) const;

	/**
	 * Shared guard and dispatch for ApplyBufferedCurves and SwapBufferedCurves. Requires the Curve Editor open with
	 * curves selected and at least one buffered curve, checks each selected curve's owner is writable and that it
	 * supports buffering and is not read-only, then forwards to FCurveEditor::ApplyBufferedCurves inside one
	 * transaction that captures each owning section and curve owner first. Afterwards it grows each section to the last
	 * key applied to it, where the section's track expands sections to their keys, and puts each section channel's
	 * default value back. Raises when no buffered curve matches the selection or only some of it. InOperation names the
	 * raise for whichever public function called in.
	 */
	void ApplyOrSwapBufferedCurves(const TCHAR* const InOperation, const bool bInSwap);

	/** The Curve Editor tree item of a Sequencer channel, or an invalid ID when the channel has none. */
	FCurveEditorTreeItemID FindCurveEditorTreeItem(const FSequencerChannelProxy& InChannel) const;

	//internal sequencer
	TWeakPtr<ISequencer> CurrentSequencer;
};

#undef UE_API
