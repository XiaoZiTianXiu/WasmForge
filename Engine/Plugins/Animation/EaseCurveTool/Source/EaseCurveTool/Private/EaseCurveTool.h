// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Curves/RichCurve.h"
#include "EaseCurve.h"
#include "EaseCurveKeySelection.h"
#include "EaseCurveToolSettings.h"
#include "EditorUndoClient.h"
#include "Internationalization/Text.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "TickableEditorObject.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FUICommandList;
class ISequencer;
class UEaseCurve;
class UEaseCurveLibrary;
enum class EMovieSceneDataChangeType;
struct FEaseCurvePreset;
struct FEaseCurveTangents;
struct FGuid;

namespace UE::EaseCurveTool
{

class FEaseCurveToolTab;
class SEaseCurveTool;

/** Current default and only implemented is DualKeyEdit. */
enum class EEaseCurveToolMode : uint8
{
	/** Edits the selected key's leave tangent and the next key's arrive tangent in the curve editor graph. */
	DualKeyEdit,
	/** Edits only the selected key.
	 * The leave tangent in the curve editor graph will set the sequence key arrive tangent.
	 * The arrive tangent in the curve editor graph will set the sequence key leave tangent. */
	SingleKeyEdit
};

/** The places a tool can be shown. Each one is handed its own widget, because a widget can sit under
 * only one parent. */
enum class EEaseCurveToolHost : uint8
{
	Tab,
	Sidebar
};

DECLARE_DELEGATE_RetVal(UEaseCurveLibrary*, FOnGetEaseCurveSelectedLibrary)
DECLARE_MULTICAST_DELEGATE_OneParam(FOnEaseCurveLibraryChanged, TWeakObjectPtr<UEaseCurveLibrary> /*InLibrary*/)

class FEaseCurveTool
	: public TSharedFromThis<FEaseCurveTool>
	, public FGCObject
	, public FSelfRegisteringEditorUndoClient
	, public FTickableEditorObject
{
public:
	static void ShowNotificationMessage(const FText& InMessageText);

	static void RecordPresetAnalytics(const TSharedPtr<FEaseCurvePreset>& InPreset, const FString& InLocation);

	/** Returns true if the clipboard paste data contains tangent information. */
	static bool TangentsFromClipboardPaste(FEaseCurveTangents& OutTangents);

	FEaseCurveTool(const TSharedRef<ISequencer>& InSequencer);

	virtual ~FEaseCurveTool() override;

	TSharedPtr<ISequencer> GetSequencer() const;

	/** Reads this tool's saved settings, binds the tool commands and sets up the tool tab
	 * @param InToolId The extender's id for this tool, which the tab builds its tab id from */
	void Init(const FName InToolId);

	/** @return The extender's id for this tool, which its tab id is built from */
	FName GetToolId() const { return ToolId; }

	/** @return The extender's id for the Sequencer type this tool edits, which its settings are keyed on */
	FName GetSequencerTypeId() const { return SequencerTypeId; }

	/** Saves this tool's view settings, and whether it means to be showing a tab when asked to */
	void SaveToolInstanceSettings(const bool bInSaveToolTabVisible = false);

	bool ShouldShowToolTab() const;
	bool IsToolTabVisible() const;
	void ShowHideToolTab(const bool bInVisible);
	void ToggleToolTabVisible();

	TSharedRef<SWidget> GenerateWidget(const EEaseCurveToolHost InHost);

	/** Runs the provided function on each widget this tool has built */
	void ForEachToolWidget(TFunctionRef<void(SEaseCurveTool&)> InFunction);

	int32 GetGraphSize() const;
	void SetGraphSize(const int32 InNewSize);

	int32 GetGridSize() const;
	void SetGridSize(const int32 InNewSize);

	bool GetGridSnap() const;
	void ToggleGridSnap();

	bool GetAutoZoomToFit() const;
	void ToggleAutoZoomToFit();

	bool GetAutoFlipTangents() const;
	void ToggleAutoFlipTangents();

	UEaseCurveLibrary* GetPresetLibrary() const;
	void SetPresetLibrary(const TWeakObjectPtr<UEaseCurveLibrary>& InPresetLibrary);

	/** Event that broadcasts when the underlying ease curve preset library has been changed */
	FOnEaseCurveLibraryChanged& OnPresetLibraryChanged() { return PresetLibraryChangedDelegate; }

	TObjectPtr<UEaseCurve> GetToolCurve() const;
	FRichCurve* GetToolRichCurve() const;

	FEaseCurveTangents GetEaseCurveTangents() const;

	/**
	 * Sets the internal ease curve tangents and optionally broadcasts a change event for the curve object.
	 * This is different from SetEaseCurveTangents_Internal in that it performs undo/redo transactions and
	 * optionally sets the selected tangents in the actual sequence.
	 */
	void SetEaseCurveTangents(const FEaseCurveTangents& InTangents
		, const EEaseCurveToolOperation InOperation
		, const bool bInBroadcastUpdate
		, const bool bInSetSequencerTangents
		, const FText& InTransactionText = NSLOCTEXT("EaseCurveTool", "SetEaseCurveTangents", "Set Ease Curve Tangents"));

	void ResetEaseCurveTangents(const EEaseCurveToolOperation InOperation);

	void FlattenOrStraightenTangents(const EEaseCurveToolOperation InOperation, const bool bInFlattenTangents);

	/** Creates a new external float curve from the internet curve editor curve. */
	UCurveBase* CreateCurveAsset() const;

	void SetSequencerKeySelectionTangents(const FEaseCurveTangents& InTangents, const EEaseCurveToolOperation InOperation = EEaseCurveToolOperation::InOut);

	bool CanApplyQuickEaseToSequencerKeySelections() const;
	void ApplyQuickEaseToSequencerKeySelections(const EEaseCurveToolOperation InOperation = EEaseCurveToolOperation::InOut);

	/** The keys selected right now, read from the Sequencer rather than from the cache a tick fills */
	FEaseCurveKeySelection ReadKeySelection() const;

	/** Eases the keys of InSelection, which the caller read and checked, with InTangents, then shows the eased
	 * keys on the graph and widgets
	 * @return False when no float or double key in InSelection has a key after it to ease to, in which case nothing changes */
	bool ApplyTangentsToKeySelection(const FEaseCurveKeySelection& InSelection
		, const FEaseCurveTangents& InTangents, const EEaseCurveToolOperation InOperation);

	/** Updates the ease curve graph view based on the active sequencer or curve editor key selection. */
	void UpdateEaseCurveFromKeySelections();

	EEaseCurveToolOperation GetToolOperation() const;
	void SetToolOperation(const EEaseCurveToolOperation InNewOperation);
	bool IsToolOperation(const EEaseCurveToolOperation InNewOperation) const;

	bool CanCopyTangentsToClipboard() const;
	void CopyTangentsToClipboard() const;
	bool CanPasteTangentsFromClipboard() const;
	void PasteTangentsFromClipboard() const;

	bool IsKeyInterpMode(const ERichCurveInterpMode InInterpMode, const ERichCurveTangentMode InTangentMode) const;
	void SetKeyInterpMode(const ERichCurveInterpMode InInterpMode, const ERichCurveTangentMode InTangentMode) const;

	void BeginTransaction(const FText& InDescription) const;
	void EndTransaction() const;

	void OpenToolSettings() const;

	FFrameRate GetTickResolution() const;
	FFrameRate GetDisplayRate() const;

	bool HasCachedKeysToEase() const;

	EEaseCurveToolError GetSelectionError() const;
	FText GetSelectionErrorText() const;

	/** @return True if the tool is operating on a curve editor key selection, False if operating on a Sequencer key selection */
	bool IsCurveEditorSelection() const;

	//~ Begin FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject

	//~ Begin FEditorUndoClient
	virtual void PostUndo(const bool bInSuccess) override;
	virtual void PostRedo(const bool bInSuccess) override;
	//~ End FEditorUndoClient

	//~ Begin FTickableEditorObject
	virtual bool IsTickable() const override;
	virtual ETickableTickType GetTickableTickType() const override;
	virtual TStatId GetStatId() const override;
	virtual void Tick(float InDeltaTime) override;
	//~ End FTickableEditorObject

	TSharedPtr<FUICommandList> GetCommandList() const;

	FEaseCurveKeySelection& GetSelectedKeyCache() { return KeyCache; }

	FEaseCurveTangents GetAverageTangentsFromKeyCache();

protected:
	/** Reads the settings saved for this tool's Sequencer type onto this tool, falling back to the
	 * defaults when that type has none saved
	 * @return The record that was read, so a caller that also needs the tab flag does not look it up again */
	FEaseCurveToolSequencerTypeSettings LoadToolInstanceSettings();

	void ApplyTangents();
	void ZoomToFit();

	void BindCommands();

	/** 
	 * Sets the internal ease curve tangents and optionally broadcasts a change event for the curve object.
	 * Changing the internal ease curve tangents will be directly reflected in the ease curve editor graph.
	 */
	void SetEaseCurveTangents_Internal(const FEaseCurveTangents& InTangents, const EEaseCurveToolOperation InOperation, const bool bInBroadcastUpdate) const;

	/** The transacted body of SetEaseCurveTangents, run whether or not the graph already shows InTangents. The caller has
	 * checked that the ease curve object is live. */
	void SetEaseCurveTangentsTransacted(const FEaseCurveTangents& InTangents
		, const EEaseCurveToolOperation InOperation
		, const bool bInBroadcastUpdate
		, const bool bInSetSequencerTangents
		, const FText& InTransactionText);

	void UpdateEaseCurveFromKeyCache();

	/** Draws the interpolation the cached keys play, a step for constant keys and a line for linear ones, with InTangents as
	 * the ease when they play cubic */
	void ShowPlayedInterpMode(const FEaseCurveTangents& InTangents);

	TWeakPtr<ISequencer> SequencerWeak;

	TSharedRef<FEaseCurveToolTab> ToolTab;

	TSharedPtr<FUICommandList> CommandList;

	TWeakObjectPtr<UEaseCurveLibrary> WeakPresetLibrary;
	FOnEaseCurveLibraryChanged PresetLibraryChangedDelegate;

	TObjectPtr<UEaseCurve> EaseCurve;

	TObjectPtr<UEaseCurveToolSettings> ToolSettings;

	EEaseCurveToolMode ToolMode = EEaseCurveToolMode::DualKeyEdit;
	EEaseCurveToolOperation OperationMode = EEaseCurveToolOperation::InOut;

	/** The widget each host was handed, kept for as long as the tool lives so a host that asks for one
	 * again gets back the graph view state it had. Nothing under them holds the tool with a shared
	 * pointer, so a widget no host shows cannot keep the tool alive. */
	TSharedPtr<SEaseCurveTool> TabToolWidget;
	TSharedPtr<SEaseCurveTool> SidebarToolWidget;

	/** The extender's id for this tool, which its tab id is built from */
	FName ToolId;

	/** The extender's id for the Sequencer type this tool edits, which its settings are keyed on. Cached
	 * because the Sequencer is only held weakly, so a later save may not be able to resolve it. */
	FName SequencerTypeId;

	/** View settings this tool owns, read from its Sequencer type's saved record when the tool is set up
	 * and again whenever another tool on that type changes one */
	int32 GraphSize = EaseCurveToolDefaults::GraphSize;
	int32 GridSize = EaseCurveToolDefaults::GridSize;
	bool bGridSnap = EaseCurveToolDefaults::bGridSnap;
	bool bAutoZoomToFit = EaseCurveToolDefaults::bAutoZoomToFit;
	bool bAutoFlipTangents = EaseCurveToolDefaults::bAutoFlipTangents;

	/** Cached data set when a new sequencer selection is made. */
	FEaseCurveKeySelection KeyCache;

	bool bRefreshForKeySelectionChange = false;

private:
	void OnSequencerSelectionChanged(TArray<FGuid> InObjectGuids);
	void OnMovieSceneDataChanged(const EMovieSceneDataChangeType InMetaData);

	void OnCurveEditorSelectionChanged();

	/** Reads the saved settings back onto this tool when the ones its Sequencer type shares are changed
	 * by another tool on that type */
	void OnSequencerTypeSettingsChanged(const FName InSequencerTypeId);
};

} // namespace UE::EaseCurveTool
