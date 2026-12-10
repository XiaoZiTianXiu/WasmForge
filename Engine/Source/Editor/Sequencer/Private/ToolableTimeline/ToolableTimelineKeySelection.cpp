// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolableTimelineKeySelection.h"
#include "Channels/MovieSceneChannel.h"
#include "CurveEditor.h"
#include "CurveEditorSelection.h"
#include "ISequencer.h"
#include "MouseInputData.h"
#include "MVVM/Selection/Selection.h"
#include "Sequencer.h"
#include "ToolableTimeline/ToolableTimelineUtils.h"
#include "ToolableTimeSliderController.h"

namespace UE::Sequencer::ToolableTimeline
{

FToolableTimelineKeySelection::FCurveModelToChannelModelMap BuildCurveModelToChannelModelMap(const FToolableTimeline& InTimeline, FCurveEditor& InCurveEditor)
{
	FToolableTimelineKeySelection::FCurveModelToChannelModelMap OutCurveModelToChannelModel;
	OutCurveModelToChannelModel.Reserve(InCurveEditor.GetCurves().Num());

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InTimeline.GetChannelModels())
	{
		const TSharedPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		const TViewModelPtr<IOutlinerExtension> LinkedOutlinerItem = ChannelModel->GetLinkedOutlinerItem();
		if (!LinkedOutlinerItem)
		{
			continue;
		}

		const TViewModelPtr<ICurveEditorTreeItemExtension> CurveEditorItem = LinkedOutlinerItem.ImplicitCast();
		if (!CurveEditorItem)
		{
			continue;
		}

		const FCurveEditorTreeItemID CurveEditorItemID = CurveEditorItem->GetCurveEditorItemID();
		if (!CurveEditorItemID.IsValid())
		{
			continue;
		}

		const FCurveEditorTreeItem* TreeItem = InCurveEditor.FindTreeItem(CurveEditorItemID);
		if (!TreeItem)
		{
			continue;
		}

		for (const FCurveModelID CurveModelID : TreeItem->GetCurves())
		{
			OutCurveModelToChannelModel.Add(CurveModelID, ChannelModel);
		}
	}

	return OutCurveModelToChannelModel;
}

TSet<FSequencerSelectedKey> BuildSelectedKeysFromCurveEditorSelection(const TMap<FCurveModelID, FKeyHandleSet>& InSelectedCurveKeys
	, const FToolableTimelineKeySelection::FCurveModelToChannelModelMap& InCurveModelToChannelModel)
{
	TSet<FSequencerSelectedKey> OutKeys;

	int32 NumSelectedKeys = 0;
	for (const TPair<FCurveModelID, FKeyHandleSet>& Pair : InSelectedCurveKeys)
	{
		NumSelectedKeys += Pair.Value.Num();
	}
	OutKeys.Reserve(NumSelectedKeys);

	for (const TPair<FCurveModelID, FKeyHandleSet>& Pair : InSelectedCurveKeys)
	{
		const TSharedPtr<FChannelModel>* ChannelModel = InCurveModelToChannelModel.Find(Pair.Key);
		if (!ChannelModel || !ChannelModel->IsValid())
		{
			continue;
		}

		for (const FKeyHandle KeyHandle : Pair.Value.AsArray())
		{
			FSequencerSelectedKey SelectedKey;
			SelectedKey.WeakChannel = *ChannelModel;
			SelectedKey.Section = (*ChannelModel)->GetSection();
			SelectedKey.KeyHandle = KeyHandle;
			OutKeys.Add(SelectedKey);
		}
	}

	return OutKeys;
}

TSet<FSequencerSelectedKey> RemapSelectedKeysToCachedChannels(const FToolableTimeline& InTimeline
	, const TSet<FSequencerSelectedKey>& InSelectedKeys)
{
	if (InSelectedKeys.IsEmpty())
	{
		return {};
	}

	const TSet<TWeakViewModelPtr<FChannelModel>>& WeakChannelModels = InTimeline.GetChannelModels();

	TSet<TSharedPtr<FChannelModel>> CachedChannelModels;
	CachedChannelModels.Reserve(WeakChannelModels.Num());

	TMap<UMovieSceneSection*, TArray<TSharedPtr<FChannelModel>>> SectionToChannelModels;

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : WeakChannelModels)
	{
		const TSharedPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		CachedChannelModels.Add(ChannelModel);

		if (UMovieSceneSection* const Section = ChannelModel->GetSection())
		{
			SectionToChannelModels.FindOrAdd(Section).Add(ChannelModel);
		}
	}

	TSet<FSequencerSelectedKey> OutKeys;
	OutKeys.Reserve(InSelectedKeys.Num());

	TArray<FKeyHandle> ChannelHandlesScratch;

	for (const FSequencerSelectedKey& SelectedKey : InSelectedKeys)
	{
		if (CachedChannelModels.Contains(SelectedKey.WeakChannel.Pin()))
		{
			OutKeys.Add(SelectedKey);
			continue;
		}

		// A rebuild can replace a key's channel model while its section and key handle live on, so find
		// the rebuilt model through them. A key handle belongs to exactly one channel.
		const TArray<TSharedPtr<FChannelModel>>* const SectionChannelModels = SectionToChannelModels.Find(SelectedKey.Section);
		if (!SectionChannelModels)
		{
			continue;
		}

		for (const TSharedPtr<FChannelModel>& ChannelModel : *SectionChannelModels)
		{
			FMovieSceneChannel* const Channel = ChannelModel->GetChannel();
			if (!Channel)
			{
				continue;
			}

			ChannelHandlesScratch.Reset();
			Channel->GetKeys(TRange<FFrameNumber>::All(), /*OutKeyTimes=*/nullptr, &ChannelHandlesScratch);

			if (ChannelHandlesScratch.Contains(SelectedKey.KeyHandle))
			{
				OutKeys.Add(FSequencerSelectedKey(*SelectedKey.Section, ChannelModel, SelectedKey.KeyHandle));
				break;
			}
		}
	}

	return OutKeys;
}

bool FToolableTimelineKeySelection::AreSelectedKeySetsEqual(const TSet<FSequencerSelectedKey>& InA, const TSet<FSequencerSelectedKey>& InB)
{
	return InA.Num() == InB.Num() && InA.Includes(InB);
}

FToolableTimelineKeySelection::FToolableTimelineKeySelection(FToolableTimeline& InTimeline)
	: Timeline(InTimeline)
{
}

FToolableTimelineKeySelection::~FToolableTimelineKeySelection()
{
	Shutdown();
}

void FToolableTimelineKeySelection::Initialize()
{
	if (const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer())
	{
		FSequencerSelection& SequencerSelection = Sequencer->GetSelection();
		SequencerKeySelectionChangedDelegate = SequencerSelection.KeySelection.OnChanged.AddRaw(this, &FToolableTimelineKeySelection::HandleSequencerKeySelectionChanged);

		EnsureCurveEditorSelectionDelegateBound(Utils::GetSequencerCurveEditor(*Sequencer));
	}
}

void FToolableTimelineKeySelection::Shutdown()
{
	UnbindCurveEditorSelectionDelegate();

	if (const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer())
	{
		FSequencerSelection& SequencerSelection = Sequencer->GetSelection();
		SequencerSelection.KeySelection.OnChanged.Remove(SequencerKeySelectionChangedDelegate);
		SequencerKeySelectionChangedDelegate.Reset();
	}
}

void FToolableTimelineKeySelection::EnsureCurveEditorSelectionDelegateBound(const TSharedPtr<FCurveEditor>& InCurveEditor)
{
	if (!InCurveEditor.IsValid())
	{
		UnbindCurveEditorSelectionDelegate();
		return;
	}

	if (WeakCurveEditor.Pin() == InCurveEditor && CurveEditorKeySelectionChangedDelegate.IsValid())
	{
		return;
	}

	UnbindCurveEditorSelectionDelegate();

	CurveEditorKeySelectionChangedDelegate = InCurveEditor->GetSelection().OnSelectionChanged().AddRaw(this
			, &FToolableTimelineKeySelection::HandleCurveEditorKeySelectionChanged);

	WeakCurveEditor = InCurveEditor;
}

void FToolableTimelineKeySelection::UnbindCurveEditorSelectionDelegate()
{
	if (const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin())
	{
		CurveEditor->GetSelection().OnSelectionChanged().Remove(CurveEditorKeySelectionChangedDelegate);
	}

	CurveEditorKeySelectionChangedDelegate.Reset();
	WeakCurveEditor.Reset();
}

void FToolableTimelineKeySelection::HandleSequencerKeySelectionChanged()
{
	if (bSyncDisabled || !IsSimpleView())
	{
		return;
	}

	TGuardValue<bool> Guard(bSyncDisabled, true);

	// The channel cache has not rebuilt for this selection yet, so filtering here would drop the keys
	// the pending recache is about to bring in. Mirror the whole set and let ReconcileSelectedKeys
	// filter it once the cache is current
	const TSet<FSequencerSelectedKey> NewSelectedKeys = BuildSelectedKeysFromSequencer();

	if (AreSelectedKeySetsEqual(NewSelectedKeys, SelectedKeys))
	{
		return;
	}

	SelectedKeys = NewSelectedKeys;

	ResetHoveredKeysAndSelectionPreview();
	SyncKeySelectionToCurveEditor();
}

void FToolableTimelineKeySelection::HandleCurveEditorKeySelectionChanged()
{
	if (bSyncDisabled || bIgnoreCurveEditorSelectionChanged || !IsSimpleView())
	{
		return;
	}

	const TSharedPtr<ISequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const TSharedPtr<FCurveEditor> CurveEditor = Utils::GetSequencerCurveEditor(*Sequencer);
	if (!CurveEditor.IsValid() || !CurveEditor->IsBroadcasting())
	{
		return;
	}

	TGuardValue<bool> Guard(bSyncDisabled, true);

	if (!ApplySelectedKeys(BuildSelectedKeysFromCurveEditor()))
	{
		return;
	}

	ClearSequencerKeySelection();
}

bool FToolableTimelineKeySelection::ApplySelectedKeys(const TSet<FSequencerSelectedKey>& InSelectedKeys)
{
	const bool bSelectedChanged = !AreSelectedKeySetsEqual(SelectedKeys, InSelectedKeys);
	const bool bHoveredChanged = !HoveredKeys.IsEmpty();
	const bool bPreviewChanged = !SelectionPreview.IsEmpty();

	if (!bSelectedChanged && !bHoveredChanged && !bPreviewChanged)
	{
		return false;
	}

	SelectedKeys = InSelectedKeys;
	HoveredKeys.Reset();
	SelectionPreview.Reset();

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	return true;
}

TSet<FSequencerSelectedKey> FToolableTimelineKeySelection::BuildSelectedKeysFromSequencer() const
{
	TSet<FSequencerSelectedKey> OutKeys;

	const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return OutKeys;
	}

	const FKeySelection& SequencerKeySelection = Sequencer->GetSelection().KeySelection;

	OutKeys.Reserve(SequencerKeySelection.Num());
	FSequencerSelectedKey::AppendKeySelection(OutKeys, SequencerKeySelection);

	return OutKeys;
}

TSet<FSequencerSelectedKey> FToolableTimelineKeySelection::BuildSelectedKeysFromCurveEditor() const
{
	const TSharedPtr<ISequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return {};
	}

	const TSharedPtr<FCurveEditor> CurveEditor = Utils::GetSequencerCurveEditor(*Sequencer);
	if (!CurveEditor.IsValid())
	{
		return {};
	}

	const TMap<FCurveModelID, FKeyHandleSet>& AllSelectedCurveKeys = CurveEditor->GetSelection().GetAll();
	const FCurveModelToChannelModelMap& CurveModelToChannelModel = GetCurveModelToChannelModelMap(*CurveEditor);

	return BuildSelectedKeysFromCurveEditorSelection(AllSelectedCurveKeys, CurveModelToChannelModel);
}

const FToolableTimelineKeySelection::FCurveModelToChannelModelMap& FToolableTimelineKeySelection::GetCurveModelToChannelModelMap(FCurveEditor& InCurveEditor) const
{
	const uint32 ActiveCurvesSerialNumber = InCurveEditor.GetActiveCurvesSerialNumber();
	const uint32 ChannelModelsSerialNumber = Timeline.GetChannelModelsSerialNumber();

	const bool bNeedsRebuild = CachedCurveEditor != &InCurveEditor
		|| CachedCurveEditorActiveCurvesSerialNumber != ActiveCurvesSerialNumber
		|| CachedChannelModelsSerialNumber != ChannelModelsSerialNumber;

	if (bNeedsRebuild)
	{
		CachedCurveModelToChannelModelMap = BuildCurveModelToChannelModelMap(Timeline, InCurveEditor);
		CachedCurveEditor = &InCurveEditor;
		CachedCurveEditorActiveCurvesSerialNumber = ActiveCurvesSerialNumber;
		CachedChannelModelsSerialNumber = ChannelModelsSerialNumber;
	}

	return CachedCurveModelToChannelModelMap;
}

bool FToolableTimelineKeySelection::IsSelectionPreviewEqual(const TMap<FSequencerSelectedKey, ESelectionPreviewState>& InPreview) const
{
	if (SelectionPreview.Num() != InPreview.Num())
	{
		return false;
	}

	for (const TPair<FSequencerSelectedKey, ESelectionPreviewState>& Pair : SelectionPreview)
	{
		const ESelectionPreviewState* OtherState = InPreview.Find(Pair.Key);
		if (!OtherState || *OtherState != Pair.Value)
		{
			return false;
		}
	}

	return true;
}

bool FToolableTimelineKeySelection::HasAnySelectedKeys() const
{
	return !SelectedKeys.IsEmpty();
}

const TSet<FSequencerSelectedKey>& FToolableTimelineKeySelection::GetSelectedKeys() const
{
	return SelectedKeys;
}

bool FToolableTimelineKeySelection::ClearSelectedKeys(const bool bInSync)
{
	if (SelectedKeys.IsEmpty())
	{
		return false;
	}

	SelectedKeys.Reset();

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	if (bInSync)
	{
		SyncSelectionToSequencerAndCurveEditor();
	}

	return true;
}

bool FToolableTimelineKeySelection::SetSelectedKeys(const TSet<FSequencerSelectedKey>& InKeys, const bool bInSync)
{
	if (AreSelectedKeySetsEqual(SelectedKeys, InKeys))
	{
		return false;
	}

	SelectedKeys = InKeys;

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	if (bInSync)
	{
		SyncSelectionToSequencerAndCurveEditor();
	}

	return true;
}

bool FToolableTimelineKeySelection::AddSelectedKeys(const TSet<FSequencerSelectedKey>& InKeys, const bool bInSync)
{
	const int32 OldNum = SelectedKeys.Num();

	for (const FSequencerSelectedKey& Key : InKeys)
	{
		SelectedKeys.Add(Key);
	}

	if (SelectedKeys.Num() == OldNum)
	{
		return false;
	}

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	if (bInSync)
	{
		SyncSelectionToSequencerAndCurveEditor();
	}

	return true;
}

bool FToolableTimelineKeySelection::HasAnyHoveredKeys() const
{
	return !HoveredKeys.IsEmpty();
}

const TSet<FSequencerSelectedKey>& FToolableTimelineKeySelection::GetHoveredKeys() const
{
	return HoveredKeys;
}

bool FToolableTimelineKeySelection::ClearHoveredKeys(const bool bInSync)
{
	if (HoveredKeys.IsEmpty())
	{
		return false;
	}

	HoveredKeys.Reset();

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	if (bInSync)
	{
		SyncSelectionToSequencerAndCurveEditor();
	}

	return true;
}

bool FToolableTimelineKeySelection::SetHoveredKeys(const TSet<FSequencerSelectedKey>& InKeys)
{
	if (AreSelectedKeySetsEqual(HoveredKeys, InKeys))
	{
		return false;
	}

	HoveredKeys = InKeys;

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	return true;
}

bool FToolableTimelineKeySelection::ClearSelectedAndHoveredKeys(const bool bInSync)
{
	const bool bSelectedChanged = !SelectedKeys.IsEmpty();
	const bool bHoveredChanged = !HoveredKeys.IsEmpty();
	const bool bPreviewChanged = !SelectionPreview.IsEmpty();

	if (!bSelectedChanged && !bHoveredChanged && !bPreviewChanged)
	{
		return false;
	}

	SelectedKeys.Reset();
	HoveredKeys.Reset();
	SelectionPreview.Reset();

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	if (bInSync)
	{
		SyncSelectionToSequencerAndCurveEditor();
	}

	return true;
}

bool FToolableTimelineKeySelection::SetSelectedAndHoveredKeys(const TSet<FSequencerSelectedKey>& InSelectedKeys, const bool bInSync)
{
	const bool bSelectedChanged = !AreSelectedKeySetsEqual(SelectedKeys, InSelectedKeys);
	const bool bHoveredChanged = !AreSelectedKeySetsEqual(HoveredKeys, InSelectedKeys);
	const bool bPreviewChanged = !SelectionPreview.IsEmpty();

	if (!bSelectedChanged && !bHoveredChanged && !bPreviewChanged)
	{
		return false;
	}

	SelectedKeys = InSelectedKeys;
	HoveredKeys = InSelectedKeys;
	SelectionPreview.Reset();

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	if (bInSync)
	{
		SyncSelectionToSequencerAndCurveEditor();
	}

	return true;
}

bool FToolableTimelineKeySelection::HasAnyPreviewSelectedKeys() const
{
	return !SelectionPreview.IsEmpty();
}

const TMap<FSequencerSelectedKey, ESelectionPreviewState>& FToolableTimelineKeySelection::GetSelectionPreview() const
{
	return SelectionPreview;
}

bool FToolableTimelineKeySelection::ClearSelectionPreview()
{
	if (SelectionPreview.IsEmpty())
	{
		return false;
	}

	SelectionPreview.Reset();

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	return true;
}

bool FToolableTimelineKeySelection::SetSelectionPreview(const TMap<FSequencerSelectedKey, ESelectionPreviewState>& InPreview)
{
	if (IsSelectionPreviewEqual(InPreview))
	{
		return false;
	}

	SelectionPreview = InPreview;

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	return true;
}

bool FToolableTimelineKeySelection::ResetHoveredKeysAndSelectionPreview()
{
	const bool bHoveredChanged = !HoveredKeys.IsEmpty();
	const bool bPreviewChanged = !SelectionPreview.IsEmpty();

	if (!bHoveredChanged && !bPreviewChanged)
	{
		return false;
	}

	HoveredKeys.Reset();
	SelectionPreview.Reset();

	Timeline.GetTimeSliderController()->InvalidateKeyRendererKeyState();

	return true;
}

bool FToolableTimelineKeySelection::IsKeySelected(const FSequencerSelectedKey& InKey) const
{
	return SelectedKeys.Contains(InKey);
}

bool FToolableTimelineKeySelection::IsKeySelected(const TViewModelPtr<IKeyExtension>& InOwner, const FKeyHandle InKey) const
{
	const TViewModelPtr<FChannelModel> ChannelModel = InOwner.ImplicitCast();
	if (!ChannelModel.IsValid())
	{
		return false;
	}

	UMovieSceneSection* const Section = ChannelModel->GetSection();
	if (!Section)
	{
		return false;
	}

	const FSequencerSelectedKey SelectedKey(*Section, ChannelModel, InKey);
	return SelectedKeys.Contains(SelectedKey);
}

bool FToolableTimelineKeySelection::IsKeyHovered(const FSequencerSelectedKey& InKey) const
{
	return HoveredKeys.Contains(InKey);
}

bool FToolableTimelineKeySelection::IsKeyHovered(const TViewModelPtr<IKeyExtension>& InOwner, const FKeyHandle InKey) const
{
	const TViewModelPtr<FChannelModel> ChannelModel = InOwner.ImplicitCast();
	if (!ChannelModel.IsValid())
	{
		return false;
	}

	UMovieSceneSection* const Section = ChannelModel->GetSection();
	if (!Section)
	{
		return false;
	}

	const FSequencerSelectedKey SelectedKey(*Section, ChannelModel, InKey);
	return HoveredKeys.Contains(SelectedKey);
}

ESelectionPreviewState FToolableTimelineKeySelection::GetKeyPreviewSelectionState(const FSequencerSelectedKey& InKey) const
{
	const ESelectionPreviewState* KeySelectionPreview = SelectionPreview.Find(InKey);
	return KeySelectionPreview ? *KeySelectionPreview : ESelectionPreviewState::Undefined;
}

EKeySelectionPreviewState FToolableTimelineKeySelection::GetPreviewSelectionState(const TViewModelPtr<IKeyExtension>& InOwner, const FKeyHandle InKey) const
{
	const TViewModelPtr<FChannelModel> ChannelModel = InOwner.ImplicitCast();
	if (!ChannelModel.IsValid())
	{
		return EKeySelectionPreviewState::Undefined;
	}

	UMovieSceneSection* const Section = ChannelModel->GetSection();
	if (!Section)
	{
		return EKeySelectionPreviewState::Undefined;
	}

	const ESelectionPreviewState KeyPreviewSelectionState = GetKeyPreviewSelectionState(FSequencerSelectedKey(*Section, ChannelModel, InKey));
	switch(KeyPreviewSelectionState)
	{
	default:
	case ESelectionPreviewState::Undefined: return EKeySelectionPreviewState::Undefined;
	case ESelectionPreviewState::Selected: return EKeySelectionPreviewState::Selected;
	case ESelectionPreviewState::NotSelected: return EKeySelectionPreviewState::NotSelected;
	}
}

bool FToolableTimelineKeySelection::SelectKeys(const TSet<FSequencerSelectedKey>& InKeys, const bool bInAddToSelection)
{
	bool bSelectionChanged = false;

	if (InKeys.IsEmpty())
	{
		bSelectionChanged |= ClearSelectedKeys(false);
		bSelectionChanged |= ClearHoveredKeys(false);
		bSelectionChanged |= ClearSelectionPreview();
	}
	else
	{
		if (bInAddToSelection)
		{
			bSelectionChanged |= AddSelectedKeys(InKeys, false);
		}
		else
		{
			bSelectionChanged |= SetSelectedKeys(InKeys, false);
		}

		bSelectionChanged |= SetHoveredKeys(InKeys);
	}

	if (bSelectionChanged)
	{
		Timeline.SyncSelectionToSequencerAndCurveEditor();
	}

	return bSelectionChanged;
}

bool FToolableTimelineKeySelection::SelectKeysUnderMouse(const FMouseInputData& InMouseInput, const bool bInAddToSelection)
{
	const TSharedRef<FToolableTimeSliderController> TimeSliderController = InMouseInput.Timeline->GetTimeSliderController();

	TSet<FSequencerSelectedKey> KeysUnderMouse;
	TimeSliderController->GetKeysUnderMouse(InMouseInput, InMouseInput.PointerEvent.GetScreenSpacePosition(), KeysUnderMouse);

	return SelectKeys(KeysUnderMouse, bInAddToSelection);
}

bool FToolableTimelineKeySelection::ReconcileSelectedKeys(const TSet<FSequencerSelectedKey>& InPreviousSelectedKeys)
{
	if (!IsSimpleView())
	{
		return false;
	}

	// Sequencer's key selection is not mirrored while the full view is active, so on the way into simple
	// view it holds the newest copy and wins over the mirrored set
	TSet<FSequencerSelectedKey> ReconciledKeys = RemapSelectedKeysToCachedChannels(Timeline, BuildSelectedKeysFromSequencer());

	// Sequencer's selection commands write straight to its global FKeySelection, and its change
	// broadcast forbids mutating that selection from inside a handler, so the mirrored set can only be
	// reconciled against the rendered channels and Sequencer's copy only emptied here, against a current cache
	if (ReconciledKeys.IsEmpty())
	{
		ReconciledKeys = RemapSelectedKeysToCachedChannels(Timeline, InPreviousSelectedKeys);
	}

	// The Curve Editor keeps its own selection across the rebuild, so it is the last source left
	const bool bReconciledFromCurveEditor = ReconciledKeys.IsEmpty();
	if (bReconciledFromCurveEditor)
	{
		ReconciledKeys = BuildSelectedKeysFromCurveEditor();
	}

	const bool bChanged = ApplySelectedKeys(ReconciledKeys);

	ClearSequencerKeySelection();

	// The Curve Editor already holds the keys it sourced, so only push back what it has never seen
	if (!bReconciledFromCurveEditor)
	{
		SyncKeySelectionToCurveEditor();
	}

	return bChanged;
}

void FToolableTimelineKeySelection::ClearSequencerKeySelection()
{
	if (!IsSimpleView())
	{
		return;
	}

	TGuardValue<bool> Guard(bSyncDisabled, true);

	const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	FSequencerSelection& SequencerSelection = Sequencer->GetSelection();

	// FSequencerCoreSelection::BroadcastSelectionChanged ensures against a selection set changing while
	// its own event is being delivered, so leave Sequencer's copy alone and let the next recache empty it
	if (SequencerSelection.IsTriggeringSelectionChangedEvents())
	{
		return;
	}

	FKeySelection& KeySelection = SequencerSelection.KeySelection;

	// Simple view maintains its own cache-driven key selection. Exporting that selection into
	// Sequencer's global FKeySelection causes SequencerSelection to prune outliner selection down
	// to the owners of the selected keys, which breaks multi-object key selection in
	// SelectedAndPinned mode by removing the other cached channels. Keep Sequencer's key selection
	// empty here and let simple view + Curve Editor remain the authority for local key selection.
	if (KeySelection.Num() > 0)
	{
		// The clear mirrors simple view's key-selection policy rather than a user change, so it must
		// not forget saved selection waiting on the post-undo rebuild
		const FSequencerSelection::FScopedSelectionMirror MirrorScope(SequencerSelection);
		const FSelectionEventSuppressor SuppressEvents(&SequencerSelection);
		KeySelection.Empty();
	}
}

void FToolableTimelineKeySelection::SyncKeySelectionToCurveEditor()
{
	if (!IsSimpleView())
	{
		return;
	}

	TGuardValue<bool> Guard(bSyncDisabled, true);

	const TSharedPtr<ISequencer> Sequencer = Timeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const TSharedPtr<FCurveEditor> CurveEditor = Utils::GetSequencerCurveEditor(*Sequencer);
	if (!CurveEditor.IsValid())
	{
		UnbindCurveEditorSelectionDelegate();
		return;
	}

	// Always ensure the curve editor key selection change delegate is bound since it may not be available on initialization
	EnsureCurveEditorSelectionDelegateBound(CurveEditor);

	TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>> SelectedKeysByChannel;
	SelectedKeysByChannel.Reserve(SelectedKeys.Num());

	for (const FSequencerSelectedKey& SelectedKey : SelectedKeys)
	{
		const TSharedPtr<FChannelModel> ChannelModel = SelectedKey.WeakChannel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		SelectedKeysByChannel.FindOrAdd(ChannelModel).Add(SelectedKey.KeyHandle);
	}

	FCurveEditorSelection& CurveEditorSelection = CurveEditor->GetSelection();

	// Suspend Curve Editor model broadcasts while we mutate key selection so Sequencer's
	// deferred curve-tree/outliner sync does not re-enter us mid-update.
	CurveEditor->SuspendBroadcast();
	ON_SCOPE_EXIT
	{
		CurveEditor->ResumeBroadcast();
	};

	const FScopedIgnoreCurveEditorSelectionChanged IgnoreCurveEditorSelectionChanged(*this);

	TMap<FCurveModelID, TArray<FKeyHandle>> SelectedHandlesByCurveModel;
	const FCurveModelToChannelModelMap& CurveModelToChannelModel = GetCurveModelToChannelModelMap(*CurveEditor);
	for (const TPair<FCurveModelID, TSharedPtr<FChannelModel>>& Pair : CurveModelToChannelModel)
	{
		if (!Pair.Value.IsValid())
		{
			continue;
		}

		const TArray<FKeyHandle>* SelectedHandles = SelectedKeysByChannel.Find(Pair.Value);
		if (!SelectedHandles)
		{
			continue;
		}

		SelectedHandlesByCurveModel.Add(Pair.Key, *SelectedHandles);
	}

	CurveEditorSelection.Replace(SelectedHandlesByCurveModel, ECurvePointType::Key);
}

void FToolableTimelineKeySelection::SyncSelectionToSequencerAndCurveEditor()
{
	if (bSyncDisabled || !IsSimpleView())
	{
		return;
	}

	TGuardValue<bool> Guard(bSyncDisabled, true);

	ClearSequencerKeySelection();
	SyncKeySelectionToCurveEditor();
}

bool FToolableTimelineKeySelection::IsSimpleView() const
{
	const TSharedPtr<FSequencer> Sequencer = Timeline.GetSequencer();
	return Sequencer.IsValid() && Sequencer->IsSimpleView();
}

} // namespace UE::Sequencer::ToolableTimeline
