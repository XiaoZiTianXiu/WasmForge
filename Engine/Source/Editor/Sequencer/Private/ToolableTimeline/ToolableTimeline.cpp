// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolableTimeline.h"
#include "Algo/Unique.h"
#include "CurveEditor.h"
#include "Components/SceneComponent.h"
#include "CurveEditorCommands.h"
#include "Editor.h"
#include "Filters/SequencerFilterBar.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Docking/TabManager.h"
#include "IKeyArea.h"
#include "GameFramework/Actor.h"
#include "Misc/KeyHelperUtils.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MovieSceneToolHelpers.h"
#include "MVVM/Extensions/IPinnableExtension.h"
#include "MVVM/Extensions/ITopLevelChannelHolderExtension.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "ScopedTransaction.h"
#include "Selection.h"
#include "Sequencer.h"
#include "SequencerCommands.h"
#include "SequencerMarkedFrameHelper.h"
#include "SequencerSelectedKey.h"
#include "SequencerSettings.h"
#include "SequencerUtilities.h"
#include "ToolableTimeline/Menus/ToolableTimelineMenu.h"
#include "ToolableTimeline/ToolableTimelineClipboard.h"
#include "ToolableTimeline/ToolableTimelineCommands.h"
#include "ToolableTimeline/ToolableTimelineUtils.h"
#include "ToolableTimeline/ToolableTimeSliderController.h"
#include "ToolableTimeline/Tools/ToolableTimelineBaseTool.h"
#include "ToolableTimeline/Widgets/SToolableTimeline.h"
#include "Widgets/Input/NumericTypeInterface.h"
#include "Widgets/Input/STextEntryPopup.h"

#define LOCTEXT_NAMESPACE "ToolableTimeline"

namespace UE::Sequencer::ToolableTimeline
{

static const TSet<TWeakViewModelPtr<FChannelModel>>& GetEmptyChannelModelSet()
{
	static const TSet<TWeakViewModelPtr<FChannelModel>> EmptyChannelModels;
	return EmptyChannelModels;
}

static void AddChannelModelToKeyIfKeyable(const TViewModelPtr<FChannelModel>& InChannelModel
	, TSet<TViewModelPtr<FChannelModel>>& InOutVisitedChannelModels
	, TSet<TWeakViewModelPtr<FChannelModel>>& OutChannelModels)
{
	if (InChannelModel.IsValid()
		&& InChannelModel->GetKeyArea().IsValid()
		&& !InOutVisitedChannelModels.Contains(InChannelModel))
	{
		InOutVisitedChannelModels.Add(InChannelModel);
		OutChannelModels.Add(InChannelModel);
	}
}

static TSet<TWeakViewModelPtr<FChannelModel>> FilterChannelModelsToKey(const FToolableTimeline& InTimeline
	, const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels)
{
	TSet<TWeakViewModelPtr<FChannelModel>> OutChannelModels;
	OutChannelModels.Reserve(InChannelModels.Num());

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InChannelModels)
	{
		const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (ChannelModel.IsValid() && InTimeline.PassesChannelFilters(*ChannelModel))
		{
			OutChannelModels.Add(WeakChannelModel);
		}
	}

	return OutChannelModels;
}

/**
 * Gathers the channels a key command acts on. Channels with selected keys bypass the filters, and
 * the binding siblings pulled in with them are filtered like any implicit target.
 */
static TSet<TWeakViewModelPtr<FChannelModel>> GetChannelModelsToKey(const FToolableTimeline& InTimeline)
{
	using namespace ToolableTimelineClipboard;

	const TSet<FSequencerSelectedKey>& SelectedKeys = InTimeline.GetKeySelection().GetSelectedKeys();
	if (SelectedKeys.IsEmpty())
	{
		return InTimeline.GetFilteredChannelModelsToKey();
	}

	// Channels with explicitly selected keys bypass the extended channel filters by design
	TSet<TWeakViewModelPtr<FChannelModel>> ExplicitlySelectedChannels;
	TSet<FGuid> SelectedObjectBindingGuids;

	for (const FSequencerSelectedKey& SelectedKey : SelectedKeys)
	{
		const TSharedPtr<FChannelModel> ChannelModel = SelectedKey.WeakChannel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		ExplicitlySelectedChannels.Add(ChannelModel);

		const TOptional<FGuid> ObjectBindingGuid = GetObjectBindingGuid(*ChannelModel);
		if (ObjectBindingGuid.IsSet())
		{
			SelectedObjectBindingGuids.Add(ObjectBindingGuid.GetValue());
		}
	}

	if (SelectedObjectBindingGuids.IsEmpty())
	{
		return ExplicitlySelectedChannels;
	}

	TSet<TWeakViewModelPtr<FChannelModel>> OutChannelModels;
	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InTimeline.GetChannelModels())
	{
		const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		const TOptional<FGuid> ObjectBindingGuid = GetObjectBindingGuid(*ChannelModel);
		if (ObjectBindingGuid.IsSet() && SelectedObjectBindingGuids.Contains(ObjectBindingGuid.GetValue())
			&& InTimeline.PassesChannelFilters(*ChannelModel))
		{
			OutChannelModels.Add(WeakChannelModel);
		}
	}

	for (const TWeakViewModelPtr<FChannelModel>& WeakSelectedChannel : ExplicitlySelectedChannels)
	{
		OutChannelModels.Add(WeakSelectedChannel);
	}

	return OutChannelModels;
}

static void GatherChannelModelsToKeyFromViewModel(const TViewModelPtr<FViewModel>& InViewModel
	, TSet<TViewModelPtr<FChannelModel>>& InOutVisitedChannelModels
	, TSet<TWeakViewModelPtr<FChannelModel>>& OutChannelModels)
{
	if (!InViewModel.IsValid())
	{
		return;
	}

	if (const TViewModelPtr<FChannelModel> ChannelModel = InViewModel->CastThisShared<FChannelModel>())
	{
		AddChannelModelToKeyIfKeyable(ChannelModel, InOutVisitedChannelModels, OutChannelModels);
	}

	if (const FChannelGroupModel* const ChannelGroup = InViewModel->CastThis<FChannelGroupModel>())
	{
		for (const TWeakViewModelPtr<FChannelModel>& WeakChannel : ChannelGroup->GetChannels())
		{
			AddChannelModelToKeyIfKeyable(WeakChannel.Pin(), InOutVisitedChannelModels, OutChannelModels);
		}
	}

	// Some rows expose their keyable channels through top-level channel holders instead of
	// regular outliner children, such as component property channels.
	if (ITopLevelChannelHolderExtension* const TopLevelChannelHolder = InViewModel->CastThis<ITopLevelChannelHolderExtension>())
	{
		for (const TViewModelPtr<FChannelGroupModel>& TopLevelChannel : TopLevelChannelHolder->GetTopLevelChannels().IterateSubList<FChannelGroupModel>())
		{
			for (const TWeakViewModelPtr<FChannelModel>& WeakChannel : TopLevelChannel->GetChannels())
			{
				AddChannelModelToKeyIfKeyable(WeakChannel.Pin(), InOutVisitedChannelModels, OutChannelModels);
			}
		}
	}

	for (FViewModelListIterator ChildIt = InViewModel->GetChildren(EViewModelListType::Outliner); ChildIt; ++ChildIt)
	{
		if (const TViewModelPtr<IOutlinerExtension> ChildOutlinerItem = ChildIt->CastThisShared<IOutlinerExtension>())
		{
			GatherChannelModelsToKeyFromViewModel(ChildOutlinerItem, InOutVisitedChannelModels, OutChannelModels);
		}
	}
}

static TSet<TWeakViewModelPtr<FChannelModel>> GetSelectedChannelModelsToKey(const FToolableTimeline& InTimeline)
{
	TSet<TWeakViewModelPtr<FChannelModel>> OutChannelModels;
	TSet<TViewModelPtr<FChannelModel>> VisitedChannelModels;

	const TSharedPtr<FSequencer> Sequencer = InTimeline.GetSequencer();
	const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer.IsValid() ? Sequencer->GetViewModel() : nullptr;
	const TSharedPtr<FSequencerSelection> Selection = ViewModel.IsValid() ? ViewModel->GetSelection() : nullptr;
	if (!Selection.IsValid())
	{
		return OutChannelModels;
	}

	for (const TViewModelPtr<IOutlinerExtension>& SelectedOutlinerItem : Selection->Outliner)
	{
		GatherChannelModelsToKeyFromViewModel(SelectedOutlinerItem, VisitedChannelModels, OutChannelModels);
	}

	return OutChannelModels;
}

static void GatherPinnedChannelModelsToKey(const TViewModelPtr<FViewModel>& InViewModel
	, TSet<TViewModelPtr<FChannelModel>>& InOutVisitedChannelModels
	, TSet<TWeakViewModelPtr<FChannelModel>>& OutChannelModels)
{
	if (!InViewModel.IsValid())
	{
		return;
	}

	if (const IPinnableExtension* const PinnableExtension = InViewModel->CastThis<IPinnableExtension>())
	{
		if (PinnableExtension->IsPinned())
		{
			GatherChannelModelsToKeyFromViewModel(InViewModel, InOutVisitedChannelModels, OutChannelModels);
			return;
		}
	}

	for (FViewModelListIterator ChildIt = InViewModel->GetChildren(EViewModelListType::Outliner); ChildIt; ++ChildIt)
	{
		GatherPinnedChannelModelsToKey(*ChildIt, InOutVisitedChannelModels, OutChannelModels);
	}
}

static TSet<TWeakViewModelPtr<FChannelModel>> GetUnfilteredDisplayModeChannelModelsToKey(const FToolableTimeline& InTimeline
	, const bool bInIncludeSelectedChannels)
{
	switch (InTimeline.GetKeyDisplay())
	{
	case ETimelineKeyDisplay::All:
		return InTimeline.GetChannelModels();

	case ETimelineKeyDisplay::Selected:
		return bInIncludeSelectedChannels
			? GetSelectedChannelModelsToKey(InTimeline) : TSet<TWeakViewModelPtr<FChannelModel>>();

	case ETimelineKeyDisplay::SelectedAndPinned:
	{
		TSet<TWeakViewModelPtr<FChannelModel>> OutChannelModels = bInIncludeSelectedChannels
			? GetSelectedChannelModelsToKey(InTimeline) : TSet<TWeakViewModelPtr<FChannelModel>>();
		// Selected and pinned sources can reach the same channel through different view-model paths.
		// Seed the visited set with selected channels before gathering pinned channels to avoid duplicates.
		TSet<TViewModelPtr<FChannelModel>> VisitedChannelModels;
		for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : OutChannelModels)
		{
			const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
			if (ChannelModel.IsValid())
			{
				VisitedChannelModels.Add(ChannelModel);
			}
		}

		const TSharedPtr<FSequencer> Sequencer = InTimeline.GetSequencer();
		const TSharedPtr<FSequencerEditorViewModel> RootViewModel = Sequencer.IsValid() ? Sequencer->GetViewModel() : nullptr;
		if (RootViewModel.IsValid())
		{
			GatherPinnedChannelModelsToKey(RootViewModel->GetRootSequenceModel(), VisitedChannelModels, OutChannelModels);
		}

		return OutChannelModels;
	}

	default:
		return TSet<TWeakViewModelPtr<FChannelModel>>();
	}
}

/**
 * Keying an object binding transforms the whole object, which the extended channel filters cannot
 * narrow. Probe the same gather the keyable channels came from with the filters off, so only the
 * filters can suppress the fallback.
 */
static bool ShouldSkipObjectBindingTransformKey(const FToolableTimeline& InTimeline
	, const TSet<TWeakViewModelPtr<FChannelModel>>& InUnfilteredChannelModels
	, const EMovieSceneTransformChannel InChannel)
{
	if (InTimeline.GetKeySelection().HasAnySelectedKeys())
	{
		return false;
	}

	return KeyHelperUtils::HasAnyTransformChannelModels(InUnfilteredChannelModels, InChannel);
}

static TSet<TWeakViewModelPtr<FChannelModel>> GetDisplayModeChannelModelsToKey(const FToolableTimeline& InTimeline
	, const bool bInIncludeSelectedChannels
	, TSet<TWeakViewModelPtr<FChannelModel>>* const OutUnfilteredChannelModels = nullptr)
{
	// Channels with explicitly selected keys bypass the extended channel filters by design
	if (InTimeline.GetKeySelection().HasAnySelectedKeys())
	{
		return GetChannelModelsToKey(InTimeline);
	}

	const bool bIsAllKeyDisplay = InTimeline.IsKeyDisplay(ETimelineKeyDisplay::All);

	// The All key display reuses its filter result, so its whole sequence gather is only copied when asked for
	TSet<TWeakViewModelPtr<FChannelModel>> UnfilteredChannelModels = (!bIsAllKeyDisplay || OutUnfilteredChannelModels)
		? GetUnfilteredDisplayModeChannelModelsToKey(InTimeline, bInIncludeSelectedChannels)
		: TSet<TWeakViewModelPtr<FChannelModel>>();

	// The All key display gathers the whole sequence, which only moves when the channels are recached, so its
	// filter result is reused. The other displays gather the live selection, so they filter on every call.
	TSet<TWeakViewModelPtr<FChannelModel>> OutChannelModels = bIsAllKeyDisplay
		? InTimeline.GetFilteredChannelModelsToKey()
		: FilterChannelModelsToKey(InTimeline, UnfilteredChannelModels);

	if (OutUnfilteredChannelModels)
	{
		*OutUnfilteredChannelModels = MoveTemp(UnfilteredChannelModels);
	}

	return OutChannelModels;
}

static bool HasSelectedActorsForAddKey()
{
	if (!GEditor)
	{
		return false;
	}

	USelection* const ActorSelection = GEditor->GetSelectedActors();
	if (ActorSelection && ActorSelection->Num() > 0)
	{
		return true;
	}

	for (FSelectedEditableComponentIterator It(GEditor->GetSelectedEditableComponentIterator()); It; ++It)
	{
		if (Cast<USceneComponent>(*It))
		{
			return true;
		}
	}
	return false;
}

static bool IsBoundObjectMatchForAddKey(UObject& SelectedObject, UObject& BoundObject)
{
	if (&SelectedObject == &BoundObject)
	{
		return true;
	}

	if (AActor* const SelectedActor = Cast<AActor>(&SelectedObject))
	{
		if (USceneComponent* const BoundSceneComponent = Cast<USceneComponent>(&BoundObject))
		{
			return BoundSceneComponent->GetOwner() == SelectedActor;
		}
	}

	if (USceneComponent* const SelectedSceneComponent = Cast<USceneComponent>(&SelectedObject))
	{
		if (AActor* const BoundActor = Cast<AActor>(&BoundObject))
		{
			return SelectedSceneComponent->GetOwner() == BoundActor;
		}
	}

	return false;
}

static bool IsSelectedObjectUnboundForAddKey(const FToolableTimeline& InTimeline, UObject& InObject, const TArray<FGuid>& InSelectedSequencerObjectGuids)
{
	const TSharedPtr<FSequencer> Sequencer = InTimeline.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return false;
	}

	// Fast path: if Sequencer has no selected bound object guids, treat this as unbound.
	// This avoids the expensive global FindCachedObjectId scan across all bindings.
	if (InSelectedSequencerObjectGuids.IsEmpty())
	{
		return true;
	}

	for (const FGuid& SelectedSequencerObjectGuid : InSelectedSequencerObjectGuids)
	{
		for (const TWeakObjectPtr<>& WeakBoundObject : Sequencer->FindObjectsInCurrentSequence(SelectedSequencerObjectGuid))
		{
			if (UObject* const BoundObject = WeakBoundObject.Get())
			{
				if (IsBoundObjectMatchForAddKey(InObject, *BoundObject))
				{
					return false;
				}
			}
		}
	}

	return true;
}

static bool HasSelectedUnboundObjectsForAddKey(const FToolableTimeline& InTimeline)
{
	if (!GEditor)
	{
		return false;
	}

	TArray<FGuid> SelectedSequencerObjectGuids;
	if (const TSharedPtr<FSequencer> Sequencer = InTimeline.GetSequencer())
	{
		Sequencer->GetSelectedObjects(SelectedSequencerObjectGuids);
	}

	// Determine whether the editor-selected object is already represented by the current
	// sequencer selection without doing a broad object-id lookup across every binding.
	USelection* const ActorSelection = GEditor->GetSelectedActors();
	if (ActorSelection && ActorSelection->Num() > 0)
	{
		for (FSelectionIterator It(*ActorSelection); It; ++It)
		{
			if (AActor* const Actor = Cast<AActor>(*It))
			{
				if (IsSelectedObjectUnboundForAddKey(InTimeline, *Actor, SelectedSequencerObjectGuids))
				{
					return true;
				}
			}
		}
		return false;
	}

	for (FSelectedEditableComponentIterator It(GEditor->GetSelectedEditableComponentIterator()); It; ++It)
	{
		if (USceneComponent* const SceneComponent = Cast<USceneComponent>(*It))
		{
			if (IsSelectedObjectUnboundForAddKey(InTimeline, *SceneComponent, SelectedSequencerObjectGuids))
			{
				return true;
			}
		}
	}

	return false;
}

static bool ShouldKeySelectedActorsForDisplayMode(const FToolableTimeline& InTimeline)
{
	return !InTimeline.GetKeySelection().HasAnySelectedKeys()
		&& InTimeline.GetKeyDisplay() != ETimelineKeyDisplay::All
		&& HasSelectedActorsForAddKey();
}

const FName FToolableTimeline::SequencerTabId = TEXT("Sequencer");

FToolableTimeline::FToolableTimeline(const FPrivateToken& InToken)
	: WeakSequencer(InToken.WeakSequencer)
	, TimeRangeArgs(InToken.TimeRangeArgs)
	, CommandList(MakeShared<FUICommandList>())
	, TimelineSettings(GetMutableDefault<UToolableTimelineSettings>())
	, TimeSliderController(MakeShared<FToolableTimeSliderController>(InToken.TimeSliderArgs, *this))
	, TrackAreaViewModel(MakeShared<FTrackAreaViewModel>())
	, KeySelection(*this)
{
	FToolableTimelineCommands::Register();
	FToolableTimelineMenu::RegisterMenu();
}

FToolableTimeline::~FToolableTimeline()
{
	Shutdown();
}

void FToolableTimeline::Initialize()
{
	BindCommands();

	if (const TSharedPtr<FSequencer> Sequencer = GetSequencer())
	{
		MovieSceneDataChangedDelegateHandle = Sequencer->OnMovieSceneDataChanged().AddSP(this, &FToolableTimeline::HandleMovieSceneDataChanged);

		// Curve-editor key edits (e.g. middle-mouse insert) only broadcast OnChannelChangedWithTime,
		// not OnMovieSceneDataChanged, so the Simple View renderer cache must also invalidate from here.
		ChannelChangedDelegateHandle = Sequencer->OnChannelChangedWithTime().AddSP(this, &FToolableTimeline::HandleChannelChanged);

		FilterBarChangedDelegateHandle = Sequencer->GetFilterBar()->OnFiltersChanged().AddLambda([this]
			(const ESequencerFilterChange InChangeType, const TSharedRef<FSequencerTrackFilter>& InFilter)
			{
				RecacheChannelModels();
			});

		const TSharedRef<ISequencerTrackFilters> FilterInterface = Sequencer->GetFilterInterface();
		FilterRequestUpdateDelegateHandle = FilterInterface->OnRequestUpdate().AddSP(this, &FToolableTimeline::RecacheChannelModels);
		FilterTextChangedDelegateHandle = FilterInterface->OnTextFilterTextChanged().AddSP(this, &FToolableTimeline::RecacheChannelModels);
		FilterMuteChangedDelegateHandle = FilterInterface->OnMuteFiltersChanged().AddLambda([this](const bool bInMuted)
			{
				RecacheChannelModels();
			});

		if (const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel())
		{
			if (const TSharedPtr<FSequencerSelection> Selection = ViewModel->GetSelection())
			{
				OutlinerSelectionChangedDelegateHandle = Selection->Outliner.OnChanged.AddSP(this, &FToolableTimeline::HandleOutlinerSelectionChanged);
			}
		}
	}

	PinStateChangedDelegateHandle = FOutlinerItemModelMixin::OnPinStateChanged().AddSP(this, &FToolableTimeline::HandlePinStateChanged);

	TimelineSettingsChangedDelegateHandle = TimelineSettings->OnSettingChanged().AddSP(this, &FToolableTimeline::HandleTimelineSettingsChanged);

	KeySelection.Initialize();

	// Sequencer skips the MovieSceneDataChanged broadcast on undo/redo when CVar Sequencer.EvaluateOnUndo is off
	// (the default), so the Simple View's cached channel/key renderer data would otherwise stay stale after an
	// undo. Register directly for undo to refresh our caches independently of that CVar.
	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
	}
}

void FToolableTimeline::Shutdown()
{
	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}

	KeySelection.Shutdown();

	if (TimelineSettingsChangedDelegateHandle.IsValid())
	{
		TimelineSettings->OnSettingChanged().Remove(TimelineSettingsChangedDelegateHandle);
		TimelineSettingsChangedDelegateHandle.Reset();
	}

	if (PinStateChangedDelegateHandle.IsValid())
	{
		FOutlinerItemModelMixin::OnPinStateChanged().Remove(PinStateChangedDelegateHandle);
		PinStateChangedDelegateHandle.Reset();
	}

	if (const TSharedPtr<FSequencer> Sequencer = GetSequencer())
	{
		if (MovieSceneDataChangedDelegateHandle.IsValid())
		{
			Sequencer->OnMovieSceneDataChanged().Remove(MovieSceneDataChangedDelegateHandle);
			MovieSceneDataChangedDelegateHandle.Reset();
		}

		if (ChannelChangedDelegateHandle.IsValid())
		{
			Sequencer->OnChannelChangedWithTime().Remove(ChannelChangedDelegateHandle);
		}

		if (FilterBarChangedDelegateHandle.IsValid())
		{
			Sequencer->GetFilterBar()->OnFiltersChanged().Remove(FilterBarChangedDelegateHandle);
			FilterBarChangedDelegateHandle.Reset();
		}

		const TSharedRef<ISequencerTrackFilters> FilterInterface = Sequencer->GetFilterInterface();
		if (FilterRequestUpdateDelegateHandle.IsValid())
		{
			FilterInterface->OnRequestUpdate().Remove(FilterRequestUpdateDelegateHandle);
			FilterRequestUpdateDelegateHandle.Reset();
		}

		if (FilterTextChangedDelegateHandle.IsValid())
		{
			FilterInterface->OnTextFilterTextChanged().Remove(FilterTextChangedDelegateHandle);
			FilterTextChangedDelegateHandle.Reset();
		}

		if (FilterMuteChangedDelegateHandle.IsValid())
		{
			FilterInterface->OnMuteFiltersChanged().Remove(FilterMuteChangedDelegateHandle);
			FilterMuteChangedDelegateHandle.Reset();
		}

		if (const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel())
		{
			if (const TSharedPtr<FSequencerSelection> Selection = ViewModel->GetSelection())
			{
				if (OutlinerSelectionChangedDelegateHandle.IsValid())
				{
					Selection->Outliner.OnChanged.Remove(OutlinerSelectionChangedDelegateHandle);
					OutlinerSelectionChangedDelegateHandle.Reset();
				}
			}
		}
	}

	ChannelChangedDelegateHandle.Reset();
}

void FToolableTimeline::BindCommands()
{
	const FToolableTimelineCommands& TimelineEditorCommands = FToolableTimelineCommands::Get();
	const FSequencerCommands& SequencerCommands = FSequencerCommands::Get();
	const FCurveEditorCommands& CurveEditorCommands = FCurveEditorCommands::Get();
	const FGenericCommands& GenericCommands = FGenericCommands::Get();

	CommandList->MapAction(CurveEditorCommands.FlattenTangents
		, FExecuteAction::CreateSP(this, &FToolableTimeline::FlattenTangents)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanFlattenTangents));

	CommandList->MapAction(CurveEditorCommands.StraightenTangents
		, FExecuteAction::CreateSP(this, &FToolableTimeline::StraightenTangents)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanStraightenTangents));

	CommandList->MapAction(CurveEditorCommands.SmartSnapKeys
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SmartSnapKeys)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanSmartSnapKeys));

	CommandList->MapAction(GenericCommands.Cut
		, FExecuteAction::CreateSP(this, &FToolableTimeline::CutSelectedKeys)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanCutSelectedKeys));

	CommandList->MapAction(GenericCommands.Copy
		, FExecuteAction::CreateSP(this, &FToolableTimeline::CopySelectedKeys)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanCopySelectedKeys));

	CommandList->MapAction(GenericCommands.Paste
		, FExecuteAction::CreateSP(this, &FToolableTimeline::PasteSelectedKeys)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanPasteSelectedKeys));

	CommandList->MapAction(GenericCommands.Delete
		, FExecuteAction::CreateSP(this, &FToolableTimeline::DeleteSelectedKeys)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanDeleteSelectedKeys));

	CommandList->MapAction(GenericCommands.SelectAll
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SelectAllKeys));

	CommandList->MapAction(SequencerCommands.SetKeyTime
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetKeyTime)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanSetKeyTime));

	CommandList->MapAction(SequencerCommands.Rekey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::Rekey)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanRekey));

	CommandList->MapAction(SequencerCommands.SnapToFrame
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SnapToFrame)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanSnapToFrame));

	CommandList->MapAction(SequencerCommands.AddTransformKey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetTransformKey, EMovieSceneTransformChannel::All)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanSetTransformKey, EMovieSceneTransformChannel::All));
	CommandList->MapAction(SequencerCommands.AddTranslationKey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetTransformKey, EMovieSceneTransformChannel::Translation)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanSetTransformKey, EMovieSceneTransformChannel::Translation));
	CommandList->MapAction(SequencerCommands.AddRotationKey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetTransformKey, EMovieSceneTransformChannel::Rotation)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanSetTransformKey, EMovieSceneTransformChannel::Rotation));
	CommandList->MapAction(SequencerCommands.AddScaleKey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetTransformKey, EMovieSceneTransformChannel::Scale)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanSetTransformKey, EMovieSceneTransformChannel::Scale));
	CommandList->MapAction(SequencerCommands.DeleteTransformKey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::DeleteTransformKey, EMovieSceneTransformChannel::All)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanDeleteTransformKey, EMovieSceneTransformChannel::All));
	CommandList->MapAction(SequencerCommands.DeleteTranslationKey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::DeleteTransformKey, EMovieSceneTransformChannel::Translation)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanDeleteTransformKey, EMovieSceneTransformChannel::Translation));
	CommandList->MapAction(SequencerCommands.DeleteRotationKey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::DeleteTransformKey, EMovieSceneTransformChannel::Rotation)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanDeleteTransformKey, EMovieSceneTransformChannel::Rotation));
	CommandList->MapAction(SequencerCommands.DeleteScaleKey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::DeleteTransformKey, EMovieSceneTransformChannel::Scale)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanDeleteTransformKey, EMovieSceneTransformChannel::Scale));

	CommandList->MapAction(SequencerCommands.SetKey
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetKey)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanSetKey));

	CommandList->MapAction(TimelineEditorCommands.SetKeyDisplay_SelectedAndPinned
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetKeyDisplay, ETimelineKeyDisplay::SelectedAndPinned)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FToolableTimeline::IsKeyDisplay, ETimelineKeyDisplay::SelectedAndPinned));

	CommandList->MapAction(TimelineEditorCommands.SetKeyDisplay_Selected
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetKeyDisplay, ETimelineKeyDisplay::Selected)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FToolableTimeline::IsKeyDisplay, ETimelineKeyDisplay::Selected));

	CommandList->MapAction(TimelineEditorCommands.SetKeyDisplay_All
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetKeyDisplay, ETimelineKeyDisplay::All)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FToolableTimeline::IsKeyDisplay, ETimelineKeyDisplay::All));

	CommandList->MapAction(TimelineEditorCommands.ZoomToFit
		, FExecuteAction::CreateSP(this, &FToolableTimeline::ZoomToFit));

	CommandList->MapAction(TimelineEditorCommands.GoToFrame
		, FExecuteAction::CreateSP(this, &FToolableTimeline::ScrubToFrame));

	CommandList->MapAction(TimelineEditorCommands.DeactivateActiveTool
		, FExecuteAction::CreateSP(this, &FToolableTimeline::DeactivateActiveTool));

	CommandList->MapAction(TimelineEditorCommands.SetSelectionRangeFromToolRange
		, FExecuteAction::CreateSP(this, &FToolableTimeline::SetSelectionRangeFromToolRange)
		, FCanExecuteAction::CreateSP(this, &FToolableTimeline::CanSetSelectionRangeFromToolRange));
}

void FToolableTimeline::UnbindCommands()
{
	const FToolableTimelineCommands& TimelineEditorCommands = FToolableTimelineCommands::Get();
	const FSequencerCommands& SequencerCommands = FSequencerCommands::Get();
	const FCurveEditorCommands& CurveEditorCommands = FCurveEditorCommands::Get();
	const FGenericCommands& GenericCommands = FGenericCommands::Get();

	CommandList->UnmapAction(CurveEditorCommands.FlattenTangents);
	CommandList->UnmapAction(CurveEditorCommands.StraightenTangents);
	CommandList->UnmapAction(CurveEditorCommands.SmartSnapKeys);

	CommandList->UnmapAction(GenericCommands.Cut);
	CommandList->UnmapAction(GenericCommands.Copy);
	CommandList->UnmapAction(GenericCommands.Paste);
	CommandList->UnmapAction(GenericCommands.Delete);
	CommandList->UnmapAction(GenericCommands.SelectAll);

	CommandList->UnmapAction(SequencerCommands.SetKeyTime);
	CommandList->UnmapAction(SequencerCommands.Rekey);
	CommandList->UnmapAction(SequencerCommands.SnapToFrame);

	CommandList->UnmapAction(SequencerCommands.AddTransformKey);
	CommandList->UnmapAction(SequencerCommands.AddTranslationKey);
	CommandList->UnmapAction(SequencerCommands.AddRotationKey);
	CommandList->UnmapAction(SequencerCommands.AddScaleKey);
	CommandList->UnmapAction(SequencerCommands.DeleteTransformKey);
	CommandList->UnmapAction(SequencerCommands.DeleteTranslationKey);
	CommandList->UnmapAction(SequencerCommands.DeleteRotationKey);
	CommandList->UnmapAction(SequencerCommands.DeleteScaleKey);
	CommandList->UnmapAction(SequencerCommands.SetKey);

	CommandList->UnmapAction(TimelineEditorCommands.SetKeyDisplay_SelectedAndPinned);
	CommandList->UnmapAction(TimelineEditorCommands.SetKeyDisplay_Selected);
	CommandList->UnmapAction(TimelineEditorCommands.SetKeyDisplay_All);

	CommandList->UnmapAction(TimelineEditorCommands.ZoomToFit);
	CommandList->UnmapAction(TimelineEditorCommands.GoToFrame);

	CommandList->UnmapAction(TimelineEditorCommands.DeactivateActiveTool);
	CommandList->UnmapAction(TimelineEditorCommands.SetSelectionRangeFromToolRange);
}

void FToolableTimeline::RecacheChannelModels()
{
	RecacheChannelModelsInternal(nullptr);
}

void FToolableTimeline::RecacheChannelModelsFromFilterResult(TSet<TWeakViewModelPtr<FChannelModel>>&& InRefilteredChannelModels)
{
	RecacheChannelModelsInternal(&InRefilteredChannelModels);
}

void FToolableTimeline::RecacheChannelModelsInternal(TSet<TWeakViewModelPtr<FChannelModel>>* const InRefilteredChannelModels)
{
	// Filter delegates recache synchronously and would strand a live press's weak-pointer caches, so
	// convert to a request the widget Tick runs once the interaction ends
	if (TimeSliderController->GetToolWithMouseDownOperation().IsValid())
	{
		RequestRecacheChannels();
		return;
	}

	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	// Sequencer can hold the only copy of the key selection, either because the full view was active
	// while it was made or because its own selection commands write straight to it, so the reconcile
	// still has to run when nothing is selected locally
	const bool bReconcileSimpleViewSelection = Sequencer.IsValid()
		&& Sequencer->IsSimpleView()
		&& (KeySelection.HasAnySelectedKeys() || Sequencer->GetSelection().KeySelection.Num() > 0);

	// The reconcile needs the selection as it stood before the rebuild, since the rebuilt cache is what
	// decides which of those keys the simple view still renders
	TSet<FSequencerSelectedKey> PreviousSelectedKeys;
	if (bReconcileSimpleViewSelection)
	{
		PreviousSelectedKeys = KeySelection.GetSelectedKeys();
	}

	KeySelection.ClearSelectedAndHoveredKeys(/*bInSync=*/!bReconcileSimpleViewSelection);

	const TSharedPtr<FToolableTimelineBaseTool> ActiveTool = TimeSliderController->GetActiveTool();
	const bool bKeepActiveTool = ActiveTool.IsValid()
		&& !ActiveTool->IsCloseRequested()
		&& ActiveTool->CanPersistThroughChannelRecache();

	if (ActiveTool.IsValid() && !bKeepActiveTool)
	{
		TimeSliderController->DeactivateTool();
	}

	// A refiltered result came from the current cache's gather, and only the filters moved, so the walk
	// can be skipped and the gather carried over
	ChannelCache = (InRefilteredChannelModels && ChannelCache.IsValid())
		? MakeShared<FToolableTimelineChannelCache>(MoveTemp(*InRefilteredChannelModels), ChannelCache->TakePreFilterChannelModels())
		: MakeShared<FToolableTimelineChannelCache>(*this);
	++ChannelModelsSerialNumber;

	// The gather moved, so the filter result is recomputed on next use
	FilteredChannelModelsToKey.Reset();

	const TSet<TWeakViewModelPtr<FChannelModel>>& WeakChannelModels = ChannelCache->GetChannelModels();

	TimeSliderController->ReinitializeKeyRenderer(WeakChannelModels);

	if (bReconcileSimpleViewSelection)
	{
		KeySelection.ReconcileSelectedKeys(PreviousSelectedKeys);
	}

	ChannelModelsChangedEvent.Broadcast(WeakChannelModels);

	if (bKeepActiveTool && ActiveTool == TimeSliderController->GetActiveTool())
	{
		ActiveTool->OnChannelModelsRecached();
	}
}

bool FToolableTimeline::PassesChannelFilters(const FChannelModel& InChannelModel) const
{
	const TSharedPtr<ISequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return false;
	}

	for (const FRegisteredChannelFilter& ChannelFilter : GetChannelFilters())
	{
		if (ChannelFilter.FilterFunction.IsSet() && !ChannelFilter.FilterFunction(*Sequencer, InChannelModel))
		{
			return false;
		}
	}

	return true;
}

TSharedPtr<FSequencer> FToolableTimeline::GetSequencer() const
{
	return WeakSequencer.Pin();
}

USequencerSettings* FToolableTimeline::GetSequencerSettings() const
{
	const TSharedPtr<ISequencer> Sequencer = GetSequencer();
	return Sequencer.IsValid() ? Sequencer->GetSequencerSettings() : nullptr;
}

TSharedPtr<FTabManager> FToolableTimeline::GetTabManager() const
{
	const TSharedPtr<ISequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return nullptr;
	}

	const TSharedPtr<IToolkitHost> ToolkitHost = Sequencer->GetToolkitHost();
	return ToolkitHost.IsValid() ? ToolkitHost->GetTabManager() : nullptr;
}

TSharedRef<SWidget> FToolableTimeline::GenerateWidget()
{
	if (!TimelineWidget.IsValid())
	{
		TimelineWidget = SNew(SToolableTimeline, SharedThis(this));
	}
	return TimelineWidget.ToSharedRef();
}

TSharedPtr<SToolableTimeline> FToolableTimeline::GetWidget() const
{
	return TimelineWidget;
}

void FToolableTimeline::PostUndo(const bool bInSuccess)
{
	if (bInSuccess)
	{
		// Only a press holding no transaction can see a successful undo (a press before the drag threshold,
		// or the retime range creation), since the transaction buffer refuses to undo while any transaction
		// is open. Abandon it uncommitted so the gesture does not finish against the restored data.
		TimeSliderController->AbandonToolWithMouseDownOperation();
	}

	// Undo/redo can revert key times, add/remove keys, or change the track structure without Sequencer
	// re-broadcasting a data change (@see CVar Sequencer.EvaluateOnUndo).
	// Rebuild the channel cache and key renderer so the timeline reflects the restored MovieScene state.
	RequestRecacheChannels();
}

void FToolableTimeline::PostRedo(const bool bInSuccess)
{
	PostUndo(bInSuccess);
}

void FToolableTimeline::HandleMovieSceneDataChanged(const EMovieSceneDataChangeType InChangeType)
{
	// A data change can move what the registered filters accept, so the filter result is recomputed on next use
	FilteredChannelModelsToKey.Reset();

	if (ShouldRecacheChannelsForDataChange(InChangeType))
	{
		// Update to include cases where a new object that is not part of sequencer has just been keyed
		RequestRecacheChannels();
	}
	else
	{
		// Rebuild only when the filter results actually changed, instead of recaching on every value change
		if (!GetChannelFilters().IsEmpty() && !IsKeyDisplay(ETimelineKeyDisplay::All))
		{
			RequestRevalidateChannelFilters();
		}

		TimeSliderController->InvalidateKeyRendererCache();
	}
}

void FToolableTimeline::HandleChannelChanged(const TArray<FFrameNumber>& InFrames, const FMovieSceneChannelMetaData* InMetaData, UMovieSceneSection* InSection)
{
	TimeSliderController->InvalidateKeyRendererCache();
}

void FToolableTimeline::HandlePinStateChanged(const TViewModelPtr<IPinnableExtension>& InPinnableExtension, const bool bInPinned)
{
	FPinnableExtensionShim::UpdateCachedPinnedState(InPinnableExtension.AsModel()->AsShared());
	RequestRecacheChannels();
}

void FToolableTimeline::HandleTimelineSettingsChanged(UObject* const InObject, FPropertyChangedEvent& InEvent)
{
	const FName MemberPropertyName = InEvent.MemberProperty ? InEvent.MemberProperty->GetFName() : NAME_None;
	const FName PropertyName = InEvent.Property ? InEvent.Property->GetFName() : NAME_None;

	if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(UToolableTimelineSettings, Settings)
		&& PropertyName == GET_MEMBER_NAME_CHECKED(FToolableTimelineInstanceSettings, KeyDisplay))
	{
		RequestRecacheChannels();
	}

	if (TimelineSettings.IsValid())
	{
		TimelineSettings->SaveConfig();
	}
}

void FToolableTimeline::HandleOutlinerSelectionChanged()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	const TSharedPtr<FToolableTimelineBaseTool> ActiveTool = TimeSliderController->GetActiveTool();

	const bool bShouldDeactivateToolOnSelectionChange = !Sequencer.IsValid()
		|| !Sequencer->IsSimpleView()
		|| TimelineSettings->Settings.bDeactivateToolOnOutlinerSelectionChange;

	if (bShouldDeactivateToolOnSelectionChange
		&& ActiveTool.IsValid()
		&& ActiveTool->ShouldDeactivateOnOutlinerSelectionChanged())
	{
		TimeSliderController->DeactivateTool();
	}

	// "All" key display already gathers the full channel set, so selection changes should not rebuild it
	if (GetKeyDisplay() != ETimelineKeyDisplay::All)
	{
		RequestRecacheChannels();
	}
}

ETimelineKeyDisplay FToolableTimeline::GetKeyDisplay() const
{
	return TimelineSettings.IsValid() ? TimelineSettings->Settings.KeyDisplay : ETimelineKeyDisplay::SelectedAndPinned;
}

bool FToolableTimeline::IsKeyDisplay(const ETimelineKeyDisplay InKeyDisplay) const
{
	return GetKeyDisplay() == InKeyDisplay;
}

void FToolableTimeline::SetKeyDisplay(const ETimelineKeyDisplay InKeyDisplay)
{
	if (TimelineSettings.IsValid() && TimelineSettings->Settings.KeyDisplay != InKeyDisplay)
	{
		TimelineSettings->Settings.KeyDisplay = InKeyDisplay;

		RequestRecacheChannels();
	}
}

TArray<FFrameNumber> FToolableTimeline::GetAllChannelKeyTimes() const
{
	if (!ChannelCache.IsValid())
	{
		return {};
	}

	TArray<FFrameNumber> OutKeyTimes;
	TArray<FFrameNumber> ScratchKeyTimes;

	// Reserve a small amount up-front to avoid early reallocations without overcommitting memory.
	OutKeyTimes.Reserve(64);
	ScratchKeyTimes.Reserve(64);

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : ChannelCache->GetChannelModels())
	{
		const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
		if (!KeyArea.IsValid())
		{
			continue;
		}

		ScratchKeyTimes.Reset();
		KeyArea->GetKeyTimes(ScratchKeyTimes);

		const int32 NumScratchKeys = ScratchKeyTimes.Num();
		if (NumScratchKeys == 0)
		{
			continue;
		}

		// Grow once per channel (amortizes better than repeated growth during Append)
		OutKeyTimes.Reserve(OutKeyTimes.Num() + NumScratchKeys);
		OutKeyTimes.Append(ScratchKeyTimes);
	}

	if (OutKeyTimes.Num() > 1)
	{
		OutKeyTimes.Sort();
		OutKeyTimes.SetNum(Algo::Unique(OutKeyTimes));
	}

	return OutKeyTimes;
}

void FToolableTimeline::ZoomToFit()
{
	const TSharedPtr<ISequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	TArray<FFrameNumber> KeyTimes;

	const TSet<FSequencerSelectedKey>& SelectedKeys = KeySelection.GetSelectedKeys();
	if (!SelectedKeys.IsEmpty())
	{
		const TArray<FSequencerSelectedKey> SelectedKeysArray = SelectedKeys.Array();
		KeyTimes.SetNumUninitialized(SelectedKeysArray.Num());
		GetKeyTimes(SelectedKeysArray, KeyTimes);
	}
	else
	{
		KeyTimes = GetAllChannelKeyTimes();
	}

	if (KeyTimes.IsEmpty())
	{
		return;
	}

	TRange<FFrameNumber> MinMaxRange;
	if (!Utils::GetMinMaxKeyRange(KeyTimes, MinMaxRange))
	{
		return;
	}

	const double SecondsPadding = FMath::Max<double>(.0, TimelineSettings->Settings.FrameKeysSecondsPadding);
	const FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();

	double StartSeconds = TickResolution.AsSeconds(MinMaxRange.GetLowerBoundValue()) - SecondsPadding;
	double EndSeconds = TickResolution.AsSeconds(MinMaxRange.GetUpperBoundValue()) + SecondsPadding;

	// Avoid inverted ranges that can happen if all keys are at the same time
	if (EndSeconds <= StartSeconds)
	{
		const double Center = .5 * (StartSeconds + EndSeconds);
		const double HalfRange = FMath::Max(SecondsPadding, .0);
		StartSeconds = Center - HalfRange;
		EndSeconds = Center + HalfRange;
	}

	Sequencer->SetViewRange(TRange<double>(StartSeconds, EndSeconds), EViewRangeInterpolation::Immediate);
}

void FToolableTimeline::ScrubToFrame()
{
	if (TimelineWidget.IsValid())
	{
		TimelineWidget->DoScrubToFrameInput();
	}
}

void FToolableTimeline::DeactivateActiveTool()
{
	TimeSliderController->DeactivateTool();
}

void FToolableTimeline::RequestRecacheChannels()
{
	// The gather is about to move, so the filter result is recomputed on next use
	FilteredChannelModelsToKey.Reset();

	if (TimelineWidget.IsValid())
	{
		TimelineWidget->RequestRecacheChannels();
	}
}

void FToolableTimeline::RequestRevalidateChannelFiltersIfMovieSceneChanged()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const UMovieSceneSequence* const Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return;
	}

	const UMovieScene* const MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return;
	}

	const FGuid MovieSceneSignature = MovieScene->GetSignature();
	if (LastMovieSceneSignature == MovieSceneSignature)
	{
		return;
	}

	LastMovieSceneSignature = MovieSceneSignature;

	// With nothing registered the filter result is the gather itself, so no routing change can move it
	if (GetChannelFilters().IsEmpty())
	{
		return;
	}

	RequestRevalidateChannelFilters();
}

void FToolableTimeline::RequestRevalidateChannelFilters()
{
	// The filter inputs moved, so the filter result is recomputed on next use
	FilteredChannelModelsToKey.Reset();

	if (TimelineWidget.IsValid())
	{
		TimelineWidget->RequestRevalidateChannelFilters();
	}
}

bool FToolableTimeline::ShouldRecacheForChannelFilters(TOptional<TSet<TWeakViewModelPtr<FChannelModel>>>& OutRefilteredChannelModels) const
{
	OutRefilteredChannelModels.Reset();

	if (!ChannelCache.IsValid())
	{
		return true;
	}

	return ChannelCache->ShouldRecacheForExtendedFilters(*this, OutRefilteredChannelModels);
}

TSharedPtr<FToolableTimelineBaseTool> FToolableTimeline::GetActiveTool() const
{
	return TimeSliderController->GetActiveTool();
}

TSharedPtr<FToolableTimelineBaseTool> FToolableTimeline::GetToolWithMouseDownOperation() const
{
	return TimeSliderController->GetToolWithMouseDownOperation();
}

const TSet<TWeakViewModelPtr<FChannelModel>>& FToolableTimeline::GetChannelModels() const
{
	return ChannelCache.IsValid() ? ChannelCache->GetChannelModels() : GetEmptyChannelModelSet();
}

const TSet<TWeakViewModelPtr<FChannelModel>>& FToolableTimeline::GetPreFilterChannelModels() const
{
	return ChannelCache.IsValid() ? ChannelCache->GetPreFilterChannelModels() : GetEmptyChannelModelSet();
}

const TSet<TWeakViewModelPtr<FChannelModel>>& FToolableTimeline::GetFilteredChannelModelsToKey() const
{
	if (!FilteredChannelModelsToKey.IsSet())
	{
		FilteredChannelModelsToKey = FilterChannelModelsToKey(*this, GetPreFilterChannelModels());
	}

	return FilteredChannelModelsToKey.GetValue();
}

void FToolableTimeline::SyncSelectionToSequencerAndCurveEditor()
{
	KeySelection.SyncSelectionToSequencerAndCurveEditor();
}

TSet<FSequencerSelectedKey> FToolableTimeline::GetScrubRangeKeys() const
{
	const TRange<FFrameNumber> ScrubRange = TimeSliderController->GetScrubWholeFrameRange();

	TSet<FSequencerSelectedKey> OutKeys;

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : GetChannelModels())
	{
		const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
		if (!KeyArea.IsValid())
		{
			continue;
		}

		UMovieSceneSection* const Section = ChannelModel->GetSection();
		if (!Section)
		{
			continue;
		}

		FMovieSceneChannel* const Channel = ChannelModel->GetChannel();
		if (!Channel)
		{
			continue;
		}

		TArray<FKeyHandle> ChannelKeyHandles;
		Channel->GetKeys(ScrubRange, nullptr, &ChannelKeyHandles);

		for (const FKeyHandle KeyHandle : ChannelKeyHandles)
		{
			OutKeys.Add(FSequencerSelectedKey(*Section, ChannelModel, KeyHandle));
		}
	}

	return OutKeys;
}

void FToolableTimeline::CenterFrameOnScreen(const double InNewValue, const bool bInCenterScrubPosition)
{
	const FFrameRate TickResolution = TimeSliderController->GetTickResolution();

	const FFrameTime NewFrameTime = FFrameTime::FromDecimal(InNewValue);
	const double NewTimeSeconds = TickResolution.AsSeconds(NewFrameTime);

	const double CurrentViewStart = TimeSliderController->GetViewRange().GetLowerBoundValue();
	const double CurrentViewEnd = TimeSliderController->GetViewRange().GetUpperBoundValue();
	const double ViewDuration = CurrentViewEnd - CurrentViewStart;

	const double NewViewStart = NewTimeSeconds - ViewDuration * 0.5;
	const double NewViewEnd = NewTimeSeconds + ViewDuration * 0.5;

	const double CurrentClampStart = TimeSliderController->GetClampRange().GetLowerBoundValue();
	const double CurrentClampEnd = TimeSliderController->GetClampRange().GetUpperBoundValue();

	const double NewClampStart = FMath::Min(CurrentClampStart, NewViewStart);
	const double NewClampEnd = FMath::Max(CurrentClampEnd, NewViewEnd);

	TimeSliderController->SetClampRange(NewClampStart, NewClampEnd);
	TimeSliderController->SetViewRange(NewViewStart, NewViewEnd, EViewRangeInterpolation::Animated);

	TimeSliderController->SetScrubPosition(NewFrameTime, true);
}

void FToolableTimeline::CutSelectedKeys()
{
	using namespace ToolableTimelineClipboard;

	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const TSharedPtr<FToolableTimelineClipboard> Clipboard = BuildClipboardFromTimelineKeys(*this, *Sequencer, EKeySource::Removable);
	if (!Clipboard.IsValid())
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("CutSelectedKeys_Transaction", "Cut Selected Keys"));

	if (Internal_DeleteSelectedKeys())
	{
		TimelineKeyClipboard = Clipboard;

		KeySelection.ClearSelectedAndHoveredKeys(/*bInSync=*/false);
	}
	else
	{
		Transaction.Cancel();
	}
}

bool FToolableTimeline::CanCutSelectedKeys() const
{
	return ToolableTimelineClipboard::HasAnyKeysForClipboardOperation(*this, ToolableTimelineClipboard::EKeySource::Removable);
}

void FToolableTimeline::CopySelectedKeys()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	TimelineKeyClipboard = ToolableTimelineClipboard::BuildClipboardFromTimelineKeys(*this, *Sequencer, ToolableTimelineClipboard::EKeySource::Displayed);
}

bool FToolableTimeline::CanCopySelectedKeys() const
{
	return ToolableTimelineClipboard::HasAnyKeysForClipboardOperation(*this, ToolableTimelineClipboard::EKeySource::Displayed);
}

void FToolableTimeline::PasteSelectedKeys()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	if (Sequencer->IsReadOnly())
	{
		FSequencerUtilities::ShowReadOnlyError();
		return;
	}

	if (!TimelineKeyClipboard.IsValid() || TimelineKeyClipboard->IsEmpty())
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("PasteSelectedKeys_Transaction", "Paste Keys"));

	if (ToolableTimelineClipboard::PasteClipboardIntoCachedChannels(*this, *Sequencer, *TimelineKeyClipboard))
	{
		// Pasting modifies the movie scene but does not broadcast a data change on its own, so without this
		// the Simple View renderer cache keeps showing the pre-paste state and the pasted keys never appear.
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		TimeSliderController->InvalidateKeyRendererCache();
	}
	else
	{
		Transaction.Cancel();
	}
}

bool FToolableTimeline::CanPasteSelectedKeys() const
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	return Sequencer.IsValid()
		&& !Sequencer->IsReadOnly()
		&& TimelineKeyClipboard.IsValid()
		&& ToolableTimelineClipboard::CanPasteClipboardIntoCachedChannels(*this, *TimelineKeyClipboard);
}

void FToolableTimeline::DeleteSelectedKeys()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	const UMovieSceneSequence* const FocusedSequence = Sequencer.IsValid() ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
	UMovieScene* const FocusedMovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	bool bDeleteMarks = false;
	if (FocusedMovieScene)
	{
		// The mark selection can hold stale indices after an undo shrinks the array, and a delete of
		// only stale indices must not commit an empty transaction
		FMarkedFrameSelection& MarkSelection = Sequencer->GetSelection().MarkedFrames;
		const TArray<FMovieSceneMarkedFrame>& MarkedFrames = FocusedMovieScene->GetMarkedFrames();
		for (const int32 MarkIndex : MarkSelection)
		{
			if (MarkedFrames.IsValidIndex(MarkIndex))
			{
				bDeleteMarks = true;
				break;
			}
		}

		// A selection of only stale indices can never delete, so it clears here the way the full
		// view's helper clears it, instead of holding the Delete command enabled forever
		if (!bDeleteMarks && MarkSelection.Num() > 0)
		{
			MarkSelection.Empty();
		}
	}

	// The union of keys and marks takes the full view's label
	const FText TransactionText = bDeleteMarks
		? LOCTEXT("DeleteSelection_Transaction", "Delete Selection")
		: LOCTEXT("DeleteSelectedKeys_Transaction", "Delete Selected Keys");
	FScopedTransaction Transaction(TransactionText);

	const bool bDeletedKeys = Internal_DeleteSelectedKeys();
	if (bDeletedKeys)
	{
		KeySelection.ClearSelectedAndHoveredKeys(/*bInSync=*/false);
	}

	// Marks select alongside keys, so a Delete of that union removes the marks too, matching the full view
	if (bDeleteMarks)
	{
		FSequencerMarkedFrameHelper::DeleteMarkedFramesByType(*Sequencer, *FocusedMovieScene, EMarkedFrameType::All, /*bInSelectedOnly=*/true);
	}

	if (!bDeletedKeys && !bDeleteMarks)
	{
		Transaction.Cancel();
	}
}

bool FToolableTimeline::CanDeleteSelectedKeys() const
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid() || Sequencer->IsReadOnly())
	{
		return false;
	}

	// Marks select alongside keys, so a delete with only marks selected still has something to remove
	return ToolableTimelineClipboard::HasAnyKeysForClipboardOperation(*this, ToolableTimelineClipboard::EKeySource::Removable)
		|| Sequencer->GetSelection().MarkedFrames.Num() > 0;
}

void FToolableTimeline::SetKeyTime()
{
	if (!TimelineWidget.IsValid())
	{
		return;
	}

	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	if (Sequencer->IsReadOnly())
	{
		FSequencerUtilities::ShowReadOnlyError();
		return;
	}

	const FSelectedKeysByChannel KeysByChannel(GetKeySelection().GetSelectedKeys().Array());
	if (KeysByChannel.SelectedChannels.IsEmpty())
	{
		return;
	}

	// Seed the popup with the first selected key's time. Use IKeyArea (offset-aware) so the default matches
	// the displayed time - committing it unchanged is then a no-op, consistent with the offset-aware apply.
	FFrameNumber CurrentKeyTime(0);
	for (const FSequencerSelectedKey& SelectedKey : GetKeySelection().GetSelectedKeys())
	{
		const TSharedPtr<FChannelModel> ChannelModel = SelectedKey.WeakChannel.Pin();
		const TSharedPtr<IKeyArea> KeyArea = ChannelModel.IsValid() ? ChannelModel->GetKeyArea() : nullptr;
		if (KeyArea.IsValid())
		{
			CurrentKeyTime = KeyArea->GetKeyTime(SelectedKey.KeyHandle);
			break;
		}
	}

	const TSharedPtr<INumericTypeInterface<double>> NumericTypeInterface = Sequencer->GetNumericTypeInterface();
	const FText DefaultText = NumericTypeInterface.IsValid()
		? FText::FromString(NumericTypeInterface->ToString(CurrentKeyTime.Value))
		: FText::AsNumber(CurrentKeyTime.Value);

	const TWeakPtr<FToolableTimeline> WeakTimeline = SharedThis(this);

	auto OnTimeCommitted = [WeakTimeline, NumericTypeInterface](const FText& InText, ETextCommit::Type InCommitType)
	{
		FSlateApplication::Get().DismissAllMenus();

		if (InCommitType != ETextCommit::OnEnter)
		{
			return;
		}

		const TSharedPtr<FToolableTimeline> Timeline = WeakTimeline.Pin();
		const TSharedPtr<FSequencer> Sequencer = Timeline.IsValid() ? Timeline->GetSequencer() : nullptr;
		if (!Sequencer.IsValid())
		{
			return;
		}

		if (Sequencer->IsReadOnly())
		{
			FSequencerUtilities::ShowReadOnlyError();
			return;
		}

		const TOptional<double> NewValue = NumericTypeInterface.IsValid()
			? NumericTypeInterface->FromString(InText.ToString(), 0)
			: TOptional<double>(FCString::Atod(*InText.ToString()));
		if (!NewValue.IsSet())
		{
			return;
		}

		const FFrameNumber NewFrame(static_cast<int32>(NewValue.GetValue()));

		FScopedTransaction Transaction(LOCTEXT("SetKeyTime_Transaction", "Set Key Time"));

		// Rebuild from the live selection at commit time rather than capturing the grouping (its
		// FSelectedChannelInfo holds raw section/channel pointers that could go stale while the popup is open).
		const FSelectedKeysByChannel CommitKeysByChannel(Timeline->GetKeySelection().GetSelectedKeys().Array());
		if (KeyHelperUtils::SetKeyTimes(CommitKeysByChannel, NewFrame))
		{
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			Timeline->GetTimeSliderController()->InvalidateKeyRendererCache();
		}
		else
		{
			Transaction.Cancel();
		}
	};

	const TSharedRef<STextEntryPopup> TextEntry = SNew(STextEntryPopup)
		.Label(LOCTEXT("SetKeyTimePopup", "New Time"))
		.DefaultText(DefaultText)
		.OnTextCommitted_Lambda(OnTimeCommitted)
		.ClearKeyboardFocusOnCommit(false)
		.SelectAllTextWhenFocused(true)
		.MaxWidth(1024.0f);

	FSlateApplication::Get().PushMenu(
		TimelineWidget.ToSharedRef(),
		FWidgetPath(),
		TextEntry,
		FSlateApplication::Get().GetCursorPos(),
		FPopupTransitionEffect(FPopupTransitionEffect::TypeInPopup)
	);
}

bool FToolableTimeline::CanSetKeyTime() const
{
	return !GetKeySelection().GetSelectedKeys().IsEmpty();
}

void FToolableTimeline::Rekey()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	if (Sequencer->IsReadOnly())
	{
		FSequencerUtilities::ShowReadOnlyError();
		return;
	}

	const FSelectedKeysByChannel KeysByChannel(GetKeySelection().GetSelectedKeys().Array());
	if (KeysByChannel.SelectedChannels.IsEmpty())
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("Rekey_Transaction", "Rekey"));

	const FFrameNumber CurrentTime = Sequencer->GetLocalTime().Time.FrameNumber;
	if (KeyHelperUtils::SetKeyTimes(KeysByChannel, CurrentTime))
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		TimeSliderController->InvalidateKeyRendererCache();
	}
	else
	{
		Transaction.Cancel();
	}
}

bool FToolableTimeline::CanRekey() const
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	return Sequencer.IsValid()
		&& !Sequencer->IsReadOnly()
		&& !GetKeySelection().GetSelectedKeys().IsEmpty();
}

void FToolableTimeline::SnapToFrame()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	if (Sequencer->IsReadOnly())
	{
		FSequencerUtilities::ShowReadOnlyError();
		return;
	}

	const FSelectedKeysByChannel KeysByChannel(GetKeySelection().GetSelectedKeys().Array());
	if (KeysByChannel.SelectedChannels.IsEmpty())
	{
		return;
	}

	const TSharedRef<FToolableTimeSliderController> Controller = GetTimeSliderController();
	const FFrameRate TickResolution = Controller->GetTickResolution();
	const FFrameRate DisplayRate = Controller->GetDisplayRate();

	FScopedTransaction Transaction(LOCTEXT("SnapToFrame_Transaction", "Snap Selected Keys to Frame"));

	if (KeyHelperUtils::SnapKeyTimes(KeysByChannel, TickResolution, DisplayRate))
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		TimeSliderController->InvalidateKeyRendererCache();
	}
	else
	{
		Transaction.Cancel();
	}
}

bool FToolableTimeline::CanSnapToFrame() const
{
	return !GetKeySelection().GetSelectedKeys().IsEmpty();
}

void FToolableTimeline::SelectAllKeys()
{
	TSet<FSequencerSelectedKey> AllKeys;

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : GetChannelModels())
	{
		const TSharedPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		UMovieSceneSection* const Section = ChannelModel->GetSection();
		if (!Section)
		{
			continue;
		}

		const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
		if (!KeyArea.IsValid())
		{
			continue;
		}

		TArray<FKeyHandle> KeyHandles;
		KeyArea->GetKeyHandles(KeyHandles);

		for (const FKeyHandle KeyHandle : KeyHandles)
		{
			AllKeys.Add(FSequencerSelectedKey(*Section, ChannelModel, KeyHandle));
		}
	}

	const bool bSelectionChanged = KeySelection.SetSelectedKeys(AllKeys, /*bInSync=*/false);
	const bool bSelectionStateChanged = KeySelection.ResetHoveredKeysAndSelectionPreview();

	if (bSelectionChanged || bSelectionStateChanged)
	{
		SyncSelectionToSequencerAndCurveEditor();
	}
}

void FToolableTimeline::ExecuteSetKeyCommand()
{
	SetKey();
}

bool FToolableTimeline::CanExecuteSetKeyCommand() const
{
	return CanSetKey();
}

void FToolableTimeline::ExecuteTransformKeyCommand()
{
	SetTransformKey(EMovieSceneTransformChannel::All);
}

void FToolableTimeline::ExecuteTransformKeyCommand(const EMovieSceneTransformChannel InChannel)
{
	SetTransformKey(InChannel);
}

bool FToolableTimeline::CanExecuteTransformKeyCommand() const
{
	return CanSetTransformKey(EMovieSceneTransformChannel::All);
}

bool FToolableTimeline::CanExecuteTransformKeyCommand(const EMovieSceneTransformChannel InChannel) const
{
	return CanSetTransformKey(InChannel);
}

void FToolableTimeline::ExecuteDeleteTransformKeyCommand(const EMovieSceneTransformChannel InChannel)
{
	DeleteTransformKey(InChannel);
}

bool FToolableTimeline::CanExecuteDeleteTransformKeyCommand(const EMovieSceneTransformChannel InChannel) const
{
	return CanDeleteTransformKey(InChannel);
}

bool FToolableTimeline::ExecuteCurveEditorAction(const TSharedPtr<const FUICommandInfo>& InCommand)
{
	const TSharedPtr<ISequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return false;
	}

	const TSharedPtr<FCurveEditor> CurveEditor = Utils::GetSequencerCurveEditor(*Sequencer);
	if (!CurveEditor.IsValid())
	{
		return false;
	}

	const TSharedPtr<FUICommandList> CurveEditorCommandList = CurveEditor->GetCommands();
	if (!CurveEditorCommandList.IsValid())
	{
		return false;
	}

	const FUIAction* const Action = CurveEditorCommandList->GetActionForCommand(InCommand);
	if (!Action)
	{
		return false;
	}

	SyncSelectionToSequencerAndCurveEditor();

	return Action->Execute();
}

bool FToolableTimeline::HasToolRangeKeys() const
{
	const TSharedPtr<FToolableTimelineBaseTool> ActiveTool = TimeSliderController->GetActiveTool();
	return ActiveTool.IsValid() && !ActiveTool->GetToolRangeKeys().IsEmpty();
}

void FToolableTimeline::SetKey()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	if (Sequencer->IsReadOnly())
	{
		FSequencerUtilities::ShowReadOnlyError();
		return;
	}

	// S/Enter should key the channels currently exposed by Simple View first. This lets
	// selected camera component properties key directly instead of being preempted by the
	// selected-actor transform fallback.
	const TSet<TWeakViewModelPtr<FChannelModel>> ChannelModels = GetDisplayModeChannelModelsToKey(*this, true);
	if (KeyHelperUtils::HasKeyableChannelModels(ChannelModels))
	{
		const FScopedTransaction Transaction(LOCTEXT("SetKey_Transaction", "Set Key"));

		const FFrameNumber KeyTime = Sequencer->GetLocalTime().Time.FrameNumber;
		FAddKeyOperation::FromChannelModels(ChannelModels).Commit(KeyTime, *Sequencer);
		return;
	}

	// If Simple View has no keyable channels yet, fall back to the legacy selected-object
	// transform keying path so unbound editor selections can still be auto-added and keyed.
	const bool bCanKeySelectedActors = ShouldKeySelectedActorsForDisplayMode(*this);
	if (bCanKeySelectedActors)
	{
		Sequencer->AddTransformKeysForSelectedObjectsInternal(EMovieSceneTransformChannel::All);
	}
}

bool FToolableTimeline::CanSetKey() const
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid() || Sequencer->IsReadOnly())
	{
		return false;
	}

	if (KeyHelperUtils::HasKeyableChannelModels(GetDisplayModeChannelModelsToKey(*this, true)))
	{
		return true;
	}

	return ShouldKeySelectedActorsForDisplayMode(*this)
		&& Sequencer->CanAddTransformKeysForSelectedObjectsInternal(EMovieSceneTransformChannel::All);
}

void FToolableTimeline::SetTransformKey(const EMovieSceneTransformChannel InChannel)
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	if (Sequencer->IsReadOnly())
	{
		FSequencerUtilities::ShowReadOnlyError();
		return;
	}

	const bool bCanKeySelectedActors = ShouldKeySelectedActorsForDisplayMode(*this);
	const bool bUseSelectedActorKeyingPath = bCanKeySelectedActors
		&& (GetKeyDisplay() == ETimelineKeyDisplay::Selected || HasSelectedUnboundObjectsForAddKey(*this));

	if (bUseSelectedActorKeyingPath)
	{
		Sequencer->AddTransformKeysForSelectedObjectsInternal(InChannel);
		return;
	}

	TSet<TWeakViewModelPtr<FChannelModel>> UnfilteredChannelModels;
	const TSet<TWeakViewModelPtr<FChannelModel>> ChannelModels =
		GetDisplayModeChannelModelsToKey(*this, /*bInIncludeSelectedChannels*/true, &UnfilteredChannelModels);
	if (!ChannelModels.IsEmpty())
	{
		const TSet<TWeakViewModelPtr<FChannelModel>> TransformChannelModels = KeyHelperUtils::GetTransformChannelModels(ChannelModels, InChannel);
		const bool bUseObjectBindingFallback = TransformChannelModels.IsEmpty()
			&& !ShouldSkipObjectBindingTransformKey(*this, UnfilteredChannelModels, InChannel);
		const TSet<FGuid> TargetObjectBindingGuids = bUseObjectBindingFallback
			? ToolableTimelineClipboard::GetObjectBindingGuidsFromChannelModels(ChannelModels) : TSet<FGuid>();

		if (!TransformChannelModels.IsEmpty() || !TargetObjectBindingGuids.IsEmpty())
		{
			const FScopedTransaction Transaction(LOCTEXT("SetTransformKey_Transaction", "Set Transform Key"));

			if (!TransformChannelModels.IsEmpty())
			{
				const FFrameNumber KeyTime = Sequencer->GetLocalTime().Time.FrameNumber;
				FAddKeyOperation::FromChannelModels(TransformChannelModels).Commit(KeyTime, *Sequencer);
			}
			else
			{
				for (const FGuid& ObjectBindingGuid : TargetObjectBindingGuids)
				{
					for (const TWeakObjectPtr<>& WeakObject : Sequencer->FindObjectsInCurrentSequence(ObjectBindingGuid))
					{
						if (UObject* const Object = WeakObject.Get())
						{
							MovieSceneToolHelpers::AddTransformKeysForObject(Object, InChannel);
						}
					}
				}
			}
		}

		return;
	}

	if (bCanKeySelectedActors)
	{
		Sequencer->AddTransformKeysForSelectedObjectsInternal(InChannel);
	}
}

bool FToolableTimeline::CanSetTransformKey(const EMovieSceneTransformChannel InChannel) const
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid() || Sequencer->IsReadOnly())
	{
		return false;
	}

	const bool bCanKeySelectedActors = ShouldKeySelectedActorsForDisplayMode(*this);
	const bool bUseSelectedActorKeyingPath = bCanKeySelectedActors
		&& (GetKeyDisplay() == ETimelineKeyDisplay::Selected || HasSelectedUnboundObjectsForAddKey(*this));
	const bool bCanAddSelectedActorTransformKey = bCanKeySelectedActors
		&& Sequencer->CanAddTransformKeysForSelectedObjectsInternal(InChannel);

	if (bUseSelectedActorKeyingPath && bCanAddSelectedActorTransformKey)
	{
		return true;
	}

	TSet<TWeakViewModelPtr<FChannelModel>> UnfilteredChannelModels;
	const TSet<TWeakViewModelPtr<FChannelModel>> KeyableChannelModels =
		GetDisplayModeChannelModelsToKey(*this, !bUseSelectedActorKeyingPath, &UnfilteredChannelModels);
	if (KeyHelperUtils::HasAnyTransformChannelModels(KeyableChannelModels, InChannel))
	{
		return true;
	}

	if (ShouldSkipObjectBindingTransformKey(*this, UnfilteredChannelModels, InChannel))
	{
		// SetTransformKey still falls through to the selected actors when it has no channels to key at all
		return KeyableChannelModels.IsEmpty() && bCanAddSelectedActorTransformKey;
	}

	const TSet<FGuid> ObjectBindingGuids = ToolableTimelineClipboard::GetObjectBindingGuidsFromChannelModels(KeyableChannelModels);
	return !ObjectBindingGuids.IsEmpty() || bCanAddSelectedActorTransformKey;
}

void FToolableTimeline::DeleteTransformKey(const EMovieSceneTransformChannel InChannel)
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const TSet<TWeakViewModelPtr<FChannelModel>> KeyableChannelModels = GetChannelModelsToKey(*this);
	if (KeyableChannelModels.IsEmpty())
	{
		return;
	}

	const TSet<TWeakViewModelPtr<FChannelModel>> TransformChannelModels = KeyHelperUtils::GetTransformChannelModels(KeyableChannelModels, InChannel);
	if (TransformChannelModels.IsEmpty())
	{
		return;
	}

	const FFrameNumber KeyTime = Sequencer->GetLocalTime().Time.FrameNumber;
	if (!KeyHelperUtils::HasKeysAtTime(TransformChannelModels, KeyTime))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DeleteTransformKey_Transaction", "Delete Transform Key"));
	KeyHelperUtils::DeleteKeysAtTime(*Sequencer, TransformChannelModels, KeyTime);
}

bool FToolableTimeline::CanDeleteTransformKey(const EMovieSceneTransformChannel InChannel) const
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid() || Sequencer->IsReadOnly())
	{
		return false;
	}

	const TSet<TWeakViewModelPtr<FChannelModel>> TransformChannelModels
		= KeyHelperUtils::GetTransformChannelModels(GetChannelModelsToKey(*this), InChannel);
	if (TransformChannelModels.IsEmpty())
	{
		return false;
	}

	return KeyHelperUtils::HasKeysAtTime(TransformChannelModels, Sequencer->GetLocalTime().Time.FrameNumber);
}

void FToolableTimeline::FlattenTangents()
{
	ExecuteCurveEditorAction(FCurveEditorCommands::Get().FlattenTangents);
}

bool FToolableTimeline::CanFlattenTangents() const
{
	return HasToolRangeKeys();
}

void FToolableTimeline::StraightenTangents()
{
	ExecuteCurveEditorAction(FCurveEditorCommands::Get().StraightenTangents);
}

bool FToolableTimeline::CanStraightenTangents() const
{
	return HasToolRangeKeys();
}

void FToolableTimeline::SmartSnapKeys()
{
	ExecuteCurveEditorAction(FCurveEditorCommands::Get().SmartSnapKeys);
}

bool FToolableTimeline::CanSmartSnapKeys() const
{
	return HasToolRangeKeys();
}

void FToolableTimeline::SetSelectionRangeFromToolRange()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const TSharedPtr<FToolableTimelineBaseTool> ActiveTool = GetActiveTool();
	if (ActiveTool.IsValid() && ActiveTool->HasValidToolRange())
	{
		Sequencer->SetSelectionRange(ActiveTool->GetToolRange());
	}
}

bool FToolableTimeline::CanSetSelectionRangeFromToolRange() const
{
	const TSharedPtr<FToolableTimelineBaseTool> ActiveTool = GetActiveTool();
	return ActiveTool.IsValid() && ActiveTool->HasValidToolRange();
}

bool FToolableTimeline::Internal_DeleteSelectedKeys()
{
	const TSharedPtr<FSequencer> Sequencer = GetSequencer();
	if (!Sequencer.IsValid())
	{
		return false;
	}

	const FFrameNumber CurrentTime = Sequencer->GetLocalTime().Time.FloorToFrame();
	TSet<UObject*> ModifiedObjects;
	bool bAnythingRemoved = false;

	const TSet<FSequencerSelectedKey>& SelectedKeys = GetKeySelection().GetSelectedKeys();
	if (!SelectedKeys.IsEmpty())
	{
		TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>> KeysByChannel;

		for (const FSequencerSelectedKey& SelectedKey : SelectedKeys)
		{
			const TSharedPtr<FChannelModel> ChannelModel = SelectedKey.WeakChannel.Pin();
			if (!ChannelModel.IsValid())
			{
				continue;
			}

			KeysByChannel.FindOrAdd(ChannelModel).Add(SelectedKey.KeyHandle);
		}

		for (const TPair<TSharedPtr<FChannelModel>, TArray<FKeyHandle>>& Pair : KeysByChannel)
		{
			const TSharedPtr<FChannelModel>& ChannelModel = Pair.Key;
			if (!ChannelModel.IsValid())
			{
				continue;
			}

			UMovieSceneSection* const Section = ChannelModel->GetSection();
			if (!Section || Section->IsReadOnly())
			{
				continue;
			}

			const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
			if (!KeyArea.IsValid() || Pair.Value.IsEmpty())
			{
				continue;
			}

			UObject* Owner = ChannelModel->GetOwningObject();
			if (!Owner)
			{
				Owner = Section;
			}

			if (Owner && !ModifiedObjects.Contains(Owner))
			{
				Owner->Modify();
				ModifiedObjects.Add(Owner);
			}

			KeyArea->DeleteKeys(Pair.Value, CurrentTime);
			bAnythingRemoved = true;
		}

		if (bAnythingRemoved)
		{
			TimeSliderController->InvalidateKeyRendererCache();
		}

		return bAnythingRemoved;
	}

	const TRange<FFrameNumber> DeleteRange = TimeSliderController->GetScrubWholeFrameRange();

	// With no explicit key selection the delete targets the section to key like an add does, so a key
	// shown on another layer's section is left alone
	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : GetFilteredChannelModelsToKey())
	{
		const TSharedPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		UMovieSceneSection* const Section = ChannelModel->GetSection();
		if (!Section || Section->IsReadOnly())
		{
			continue;
		}

		const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
		if (!KeyArea.IsValid())
		{
			continue;
		}

		TArray<FKeyHandle> KeyHandles;
		KeyArea->GetKeyHandles(KeyHandles, DeleteRange);
		if (KeyHandles.IsEmpty())
		{
			continue;
		}

		TArray<FFrameNumber> KeyTimes;
		KeyTimes.SetNumUninitialized(KeyHandles.Num());
		KeyArea->GetKeyTimes(KeyHandles, KeyTimes);

		TArray<FKeyHandle> MatchingKeyHandles;
		for (int32 KeyIndex = 0; KeyIndex < KeyHandles.Num(); ++KeyIndex)
		{
			if (KeyTimes[KeyIndex] == CurrentTime)
			{
				MatchingKeyHandles.Add(KeyHandles[KeyIndex]);
			}
		}

		if (MatchingKeyHandles.IsEmpty())
		{
			continue;
		}

		UObject* Owner = ChannelModel->GetOwningObject();
		if (!Owner)
		{
			Owner = Section;
		}

		if (Owner && !ModifiedObjects.Contains(Owner))
		{
			Owner->Modify();
			ModifiedObjects.Add(Owner);
		}

		KeyArea->DeleteKeys(MatchingKeyHandles, CurrentTime);
		bAnythingRemoved = true;
	}

	if (bAnythingRemoved)
	{
		TimeSliderController->InvalidateKeyRendererCache();
	}

	return bAnythingRemoved;
}

bool FToolableTimeline::ShouldRecacheChannelsForDataChange(const EMovieSceneDataChangeType InChangeType) const
{
	switch (InChangeType)
	{
	case EMovieSceneDataChangeType::TrackValueChanged:
	case EMovieSceneDataChangeType::TrackValueChangedRefreshImmediately:
		if (const TSharedPtr<FSequencer> Sequencer = GetSequencer())
		{
			return Sequencer->GetFilterBar()->ShouldUpdateOnTrackValueChanged();
		}

		return false;

	case EMovieSceneDataChangeType::MovieSceneStructureItemAdded:
	case EMovieSceneDataChangeType::MovieSceneStructureItemRemoved:
	case EMovieSceneDataChangeType::MovieSceneStructureItemsChanged:
	case EMovieSceneDataChangeType::ActiveMovieSceneChanged:
	case EMovieSceneDataChangeType::RefreshAllImmediately:
	case EMovieSceneDataChangeType::Unknown:
	case EMovieSceneDataChangeType::RefreshTree:
	default:
		return true;
	}
}

} // namespace UE::Sequencer::ToolableTimeline

#undef LOCTEXT_NAMESPACE
