// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerSimpleViewExtension.h"
#include "AnimDetails/AnimDetailsProxyManager.h"
#include "AnimDetails/AnimDetailsSelection.h"
#include "AnimDetails/AnimDetailsSettings.h"
#include "AnimDetails/Widgets/SAnimDetailsOptions.h"
#include "AnimLayers/AnimLayers.h"
#include "AnimLayers/SAnimLayerComboBox.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "ControlRig.h"
#include "ControlRigEditorStyle.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MovieSceneTrack.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/ViewModelIterators.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "SequencerToolMenuContext.h"
#include "SimpleView/SequencerSimpleViewExtender.h"
#include "ToolMenu.h"
#include "ToolMenus.h"

#define LOCTEXT_NAMESPACE "SequencerSimpleViewExtension"

namespace UE::ControlRig::SimpleView
{

static const FName SimpleViewControlRigToolbarOwner(TEXT("SimpleViewControlRigToolbar"));

static FDelegateHandle ChannelFilterDelegateHandle;
static FDelegateHandle AnimDetailsChannelFilterDelegateHandle;
static FDelegateHandle AnimDetailsSelectionChangedDelegateHandle;
static FDelegateHandle AnimDetailsSettingChangedDelegateHandle;
static FDelegateHandle AdditionalSelectedModelsDelegateHandle;

/** @return True when any anim layer claims the section */
static bool IsSectionInAnimLayers(const UAnimLayers& InAnimLayers, const UMovieSceneSection& InSection)
{
	for (const UAnimLayer* const AnimLayer : InAnimLayers.AnimLayers)
	{
		if (!AnimLayer)
		{
			continue;
		}

		if (AnimLayer->HasSection(InSection))
		{
			return true;
		}
	}

	return false;
}

/** @return True when any anim layer is selected in the anim layers list */
static bool HasAnimLayerSelection(const UAnimLayers& InAnimLayers)
{
	for (const UAnimLayer* const AnimLayer : InAnimLayers.AnimLayers)
	{
		if (AnimLayer && AnimLayer->GetSelectedInList())
		{
			return true;
		}
	}

	return false;
}

/** @return true when an anim layer selected in the list claims the section */
static bool IsSectionInSelectedAnimLayers(const UAnimLayers& InAnimLayers, const UMovieSceneSection& InSection)
{
	for (const UAnimLayer* const AnimLayer : InAnimLayers.AnimLayers)
	{
		if (AnimLayer && AnimLayer->GetSelectedInList() && AnimLayer->HasSection(InSection))
		{
			return true;
		}
	}

	return false;
}

/**
 * Routes a Control Rig channel to the section its control keys into. Channels the section owns rather than a
 * control, such as the Weight or a constraint, have no control name to look up and nothing routes them, so
 * their keys always land on their own section.
 */
static UMovieSceneSection* ResolveControlRigSectionToKey(UMovieSceneControlRigParameterSection& InControlRigSection
	, const FMovieSceneChannel* const InChannel)
{
	const UMovieSceneControlRigParameterTrack* const ControlRigTrack = InControlRigSection.GetTypedOuter<UMovieSceneControlRigParameterTrack>();
	if (!ControlRigTrack)
	{
		return &InControlRigSection;
	}

	const MovieScene::FControlRigChannelMetaData ChannelMetaData = InControlRigSection.GetChannelMetaData(InChannel);
	if (!ChannelMetaData)
	{
		return &InControlRigSection;
	}

	if (UMovieSceneSection* const SectionToKey = ControlRigTrack->GetSectionToKey(ChannelMetaData.GetControlName()))
	{
		return SectionToKey;
	}

	return &InControlRigSection;
}

UMovieSceneSection* ResolveSectionToKey(UMovieSceneSection& InChannelSection, const FMovieSceneChannel* const InChannel)
{
	if (UMovieSceneControlRigParameterSection* const ControlRigSection = Cast<UMovieSceneControlRigParameterSection>(&InChannelSection))
	{
		return ResolveControlRigSectionToKey(*ControlRigSection, InChannel);
	}

	const UMovieSceneTrack* const Track = InChannelSection.GetTypedOuter<UMovieSceneTrack>();
	if (!Track)
	{
		return &InChannelSection;
	}

	if (UMovieSceneSection* const SectionToKey = Track->GetSectionToKey())
	{
		return SectionToKey;
	}

	return &InChannelSection;
}

bool IsSectionOwnedChannel(UMovieSceneSection& InChannelSection, const FMovieSceneChannel* const InChannel)
{
	if (UMovieScene3DTransformSection* const TransformSection = Cast<UMovieScene3DTransformSection>(&InChannelSection))
	{
		return InChannel == TransformSection->GetWeightChannel();
	}

	const UMovieSceneControlRigParameterSection* const ControlRigSection =
		Cast<UMovieSceneControlRigParameterSection>(&InChannelSection);
	if (!ControlRigSection)
	{
		return false;
	}

	return !ControlRigSection->GetChannelMetaData(InChannel);
}

/**
 * @return true when no anim layer claims the channel's section, when an anim layer selected in the list owns
 * it, or, without a list selection, when the channel's keys land on its own section
 */
static bool ShouldChannelPassSectionToKeyFilter(const UAnimLayers& InAnimLayers, const Sequencer::FChannelModel& InChannelModel)
{
	UMovieSceneSection* const ChannelSection = InChannelModel.GetSection();
	if (!ChannelSection)
	{
		return false;
	}

	// A section no anim layer claims is left alone, whatever its blend type. That covers multi section
	// tracks outside the anim layer system, whose extra sections would otherwise be hidden.
	if (!IsSectionInAnimLayers(InAnimLayers, *ChannelSection))
	{
		return true;
	}

	// A list selection scopes the display to the selected layers, so a claimed section only shows its keys
	// when a selected layer owns it. A freshly created empty layer is selected and owns nothing, so the
	// timeline goes empty instead of keeping the base layer keys on screen.
	if (HasAnimLayerSelection(InAnimLayers))
	{
		return IsSectionInSelectedAnimLayers(InAnimLayers, *ChannelSection);
	}

	const FMovieSceneChannel* const Channel = InChannelModel.GetChannel();

	// A channel the section owns keys onto its own section, whatever the track routes for its properties
	if (IsSectionOwnedChannel(*ChannelSection, Channel))
	{
		return true;
	}

	return ResolveSectionToKey(*ChannelSection, Channel) == ChannelSection;
}

/**
 * Simple View can recache channels while Sequencer is scrubbing. Cache the Control Rig
 * selected-control expansion so scrub-time recaches only validate/replay known channels
 * instead of walking every channel and rebuilding section metadata.
 */
class FControlRigSelectedChannelCache
{
public:
	void EnumerateForCurrentControlSelection(const ISequencer& InSequencer
		, TFunctionRef<bool(const Sequencer::FViewModelPtr&)> InCallback);

private:
	struct FCachedControlRigSectionChannels
	{
		TWeakObjectPtr<const UMovieSceneControlRigParameterSection> WeakSection;
		TWeakObjectPtr<UControlRig> WeakControlRig;
		TWeakPtr<const FMovieSceneChannelProxy> WeakChannelProxy;
	};

	struct FCachedControlSelectionChannels
	{
		TWeakPtr<const ISequencer> WeakSequencer;
		TWeakObjectPtr<const UMovieScene> WeakMovieScene;
		FGuid MovieSceneSignature;
		TMap<TWeakObjectPtr<UControlRig>, TSet<FName>> SelectedControlsByRig;
		TArray<FCachedControlRigSectionChannels> ControlRigSectionChannels;
		TArray<Sequencer::TWeakViewModelPtr<Sequencer::FChannelModel>> ChannelModels;
	};

	struct FSectionChannelControlNameCache
	{
		TWeakPtr<const FMovieSceneChannelProxy> WeakChannelProxy;
		TMap<const FMovieSceneChannel*, FName> ControlNameByChannel;
	};

	static TSet<FName> BuildSelectedControlSet(const UControlRig& InControlRig);

	const TSet<FName>& FindOrCacheSelectedControls(UControlRig& InControlRig
		, TMap<TWeakObjectPtr<UControlRig>, TSet<FName>>& InOutSelectedControlsByRig);

	bool DoesCachedControlRigSelectionStillMatch(const FCachedControlSelectionChannels& InCachedChannels);

	bool DoCachedControlRigSectionChannelsStillMatch(const FCachedControlSelectionChannels& InCachedChannels);

	bool SectionContainsAnySelectedControl(const UMovieSceneControlRigParameterSection& InControlRigSection
		, const TSet<FName>& InSelectedControls);

	FSectionChannelControlNameCache& FindOrCacheSectionNameCache(const UMovieSceneControlRigParameterSection& InControlRigSection);

	FName GetControlNameForChannel(FSectionChannelControlNameCache& InOutNameCache
		, const UMovieSceneControlRigParameterSection& InControlRigSection, const FMovieSceneChannel* const InChannel);

	static bool IsLiveChannelModel(const Sequencer::TViewModelPtr<Sequencer::FChannelModel>& InChannelModel);

	static bool PinLiveChannelModels(const TArray<Sequencer::TWeakViewModelPtr<Sequencer::FChannelModel>>& InChannelModels
		, const bool bInDeadModelInvalidates, TArray<Sequencer::TViewModelPtr<Sequencer::FChannelModel>>& OutPinnedChannelModels);

	static void InvokeCallbackOnChannelModels(const TArray<Sequencer::TViewModelPtr<Sequencer::FChannelModel>>& InChannelModels
		, const TFunctionRef<bool(const Sequencer::FViewModelPtr&)>& InCallback);

	FCachedControlSelectionChannels GatherChannelModelsForCurrentControlSelection(const ISequencer& InSequencer);

	FCachedControlSelectionChannels* FindCachedControlSelectionChannels(const ISequencer& InSequencer);

	bool EnumerateCachedChannelModelsForCurrentControlSelection(const ISequencer& InSequencer
		, const TFunctionRef<bool(const Sequencer::FViewModelPtr&)>& InCallback);

	void CompactStaleEntries();

	TArray<FCachedControlSelectionChannels> CachedControlSelectionChannels;
	TMap<TWeakObjectPtr<const UMovieSceneControlRigParameterSection>, FSectionChannelControlNameCache> CachedControlNamesBySection;
};

void FControlRigSelectedChannelCache::CompactStaleEntries()
{
	for (auto It = CachedControlNamesBySection.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = CachedControlSelectionChannels.CreateIterator(); It; ++It)
	{
		if (!It->WeakSequencer.IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

TSet<FName> FControlRigSelectedChannelCache::BuildSelectedControlSet(const UControlRig& InControlRig)
{
	// CurrentControlSelection can repeat a directly manipulated control, so dedupe into a set
	return TSet<FName>(InControlRig.CurrentControlSelection());
}

const TSet<FName>& FControlRigSelectedChannelCache::FindOrCacheSelectedControls(UControlRig& InControlRig
	, TMap<TWeakObjectPtr<UControlRig>, TSet<FName>>& InOutSelectedControlsByRig)
{
	const TSet<FName>* SelectedControls = InOutSelectedControlsByRig.Find(&InControlRig);
	if (!SelectedControls)
	{
		SelectedControls = &InOutSelectedControlsByRig.Add(&InControlRig, BuildSelectedControlSet(InControlRig));
	}

	return *SelectedControls;
}

bool FControlRigSelectedChannelCache::DoesCachedControlRigSelectionStillMatch(const FCachedControlSelectionChannels& InCachedChannels)
{
	for (const TPair<TWeakObjectPtr<UControlRig>, TSet<FName>>& RigSelection : InCachedChannels.SelectedControlsByRig)
	{
		const UControlRig* const ControlRig = RigSelection.Key.Get();
		if (!ControlRig)
		{
			return false;
		}

		const TSet<FName> CurrentSelectedControls = BuildSelectedControlSet(*ControlRig);
		if (CurrentSelectedControls.Num() != RigSelection.Value.Num()
			|| !RigSelection.Value.Includes(CurrentSelectedControls))
		{
			return false;
		}
	}

	return true;
}

bool FControlRigSelectedChannelCache::DoCachedControlRigSectionChannelsStillMatch(const FCachedControlSelectionChannels& InCachedChannels)
{
	for (const FCachedControlRigSectionChannels& CachedSectionChannels : InCachedChannels.ControlRigSectionChannels)
	{
		const UMovieSceneControlRigParameterSection* const Section = CachedSectionChannels.WeakSection.Get();
		if (!Section || CachedSectionChannels.WeakChannelProxy.Pin().Get() != &Section->GetChannelProxy())
		{
			return false;
		}

		// Catches a rig that instantiated or was replaced after the gather, which the selection snapshot cannot see
		if (Section->GetControlRig() != CachedSectionChannels.WeakControlRig.Get())
		{
			return false;
		}
	}

	return true;
}

bool FControlRigSelectedChannelCache::SectionContainsAnySelectedControl(const UMovieSceneControlRigParameterSection& InControlRigSection
	, const TSet<FName>& InSelectedControls)
{
	if (InSelectedControls.IsEmpty())
	{
		return false;
	}

	// Older/dynamic sections can have incomplete channel maps. Fall back to metadata checks for those.
	if (InControlRigSection.ControlChannelMap.IsEmpty())
	{
		return true;
	}

	for (const FName ControlName : InSelectedControls)
	{
		if (InControlRigSection.ControlChannelMap.Contains(ControlName))
		{
			return true;
		}
	}

	for (const FSpaceControlNameAndChannel& SpaceChannel : InControlRigSection.GetSpaceChannels())
	{
		if (InSelectedControls.Contains(SpaceChannel.ControlName))
		{
			return true;
		}
	}

	return false;
}

FControlRigSelectedChannelCache::FSectionChannelControlNameCache& FControlRigSelectedChannelCache::FindOrCacheSectionNameCache(
	const UMovieSceneControlRigParameterSection& InControlRigSection)
{
	const TWeakObjectPtr<const UMovieSceneControlRigParameterSection> WeakControlRigSection(&InControlRigSection);
	FSectionChannelControlNameCache& Cache = CachedControlNamesBySection.FindOrAdd(WeakControlRigSection);
	const FMovieSceneChannelProxy& CurrentChannelProxy = InControlRigSection.GetChannelProxy();
	if (Cache.WeakChannelProxy.Pin().Get() != &CurrentChannelProxy)
	{
		Cache.WeakChannelProxy = CurrentChannelProxy.AsWeak();
		Cache.ControlNameByChannel.Reset();
	}

	return Cache;
}

FName FControlRigSelectedChannelCache::GetControlNameForChannel(FSectionChannelControlNameCache& InOutNameCache
	, const UMovieSceneControlRigParameterSection& InControlRigSection, const FMovieSceneChannel* const InChannel)
{
	if (!InChannel)
	{
		return NAME_None;
	}

	if (const FName* const CachedControlName = InOutNameCache.ControlNameByChannel.Find(InChannel))
	{
		return *CachedControlName;
	}

	const MovieScene::FControlRigChannelMetaData ChannelMetaData = InControlRigSection.GetChannelMetaData(InChannel);
	const FName ControlName = ChannelMetaData ? ChannelMetaData.GetControlName() : NAME_None;
	InOutNameCache.ControlNameByChannel.Add(InChannel, ControlName);

	return ControlName;
}

FControlRigSelectedChannelCache::FCachedControlSelectionChannels FControlRigSelectedChannelCache::GatherChannelModelsForCurrentControlSelection(
	const ISequencer& InSequencer)
{
	using namespace UE::Sequencer;

	FCachedControlSelectionChannels OutCachedChannels;
	OutCachedChannels.WeakSequencer = InSequencer.AsShared();

	if (const UMovieSceneSequence* const FocusedSequence = InSequencer.GetFocusedMovieSceneSequence())
	{
		if (const UMovieScene* const MovieScene = FocusedSequence->GetMovieScene())
		{
			OutCachedChannels.WeakMovieScene = MovieScene;
			OutCachedChannels.MovieSceneSignature = MovieScene->GetSignature();
		}
	}

	const TSharedPtr<FSequencerEditorViewModel> ViewModel = InSequencer.GetViewModel();
	if (!ViewModel.IsValid())
	{
		return OutCachedChannels;
	}

	const TViewModelPtr<FViewModel> RootModel = ViewModel->GetRootModel();
	if (!RootModel.IsValid())
	{
		return OutCachedChannels;
	}

	TMap<TWeakObjectPtr<UControlRig>, TSet<FName>> SelectedControlsByRig;
	TSet<const UMovieSceneControlRigParameterSection*> ProcessedSections;

	const bool bIncludeRootNode = false;
	for (TParentFirstChildIterator<FSectionModel> SectionIt(RootModel, bIncludeRootNode); SectionIt; ++SectionIt)
	{
		// A section subtree never contains another section, so only the channel walk below needs to descend into it
		SectionIt.IgnoreCurrentChildren();

		const TViewModelPtr<FSectionModel> SectionModel = *SectionIt;
		if (!SectionModel.IsValid())
		{
			continue;
		}

		const UMovieSceneControlRigParameterSection* const ControlRigSection = Cast<UMovieSceneControlRigParameterSection>(SectionModel->GetSection());
		if (!ControlRigSection || ProcessedSections.Contains(ControlRigSection))
		{
			continue;
		}

		ProcessedSections.Add(ControlRigSection);

		UControlRig* const ControlRig = ControlRigSection->GetControlRig();

		FCachedControlRigSectionChannels& SectionChannels = OutCachedChannels.ControlRigSectionChannels.AddDefaulted_GetRef();
		SectionChannels.WeakSection = ControlRigSection;
		SectionChannels.WeakControlRig = ControlRig;
		SectionChannels.WeakChannelProxy = ControlRigSection->GetChannelProxy().AsWeak();

		if (!ControlRig)
		{
			continue;
		}

		const TSet<FName>& SelectedControls = FindOrCacheSelectedControls(*ControlRig, SelectedControlsByRig);
		if (!SectionContainsAnySelectedControl(*ControlRigSection, SelectedControls))
		{
			continue;
		}

		FSectionChannelControlNameCache& NameCache = FindOrCacheSectionNameCache(*ControlRigSection);

		for (const TViewModelPtr<FChannelModel>& ChannelModel : SectionModel->GetDescendantsOfType<FChannelModel>())
		{
			if (!IsLiveChannelModel(ChannelModel))
			{
				continue;
			}

			const FName ControlName = GetControlNameForChannel(NameCache, *ControlRigSection, ChannelModel->GetChannel());
			if (ControlName == NAME_None || !SelectedControls.Contains(ControlName))
			{
				continue;
			}

			OutCachedChannels.ChannelModels.Add(ChannelModel);
		}
	}

	OutCachedChannels.SelectedControlsByRig = MoveTemp(SelectedControlsByRig);

	return OutCachedChannels;
}

FControlRigSelectedChannelCache::FCachedControlSelectionChannels* FControlRigSelectedChannelCache::FindCachedControlSelectionChannels(
	const ISequencer& InSequencer)
{
	for (FCachedControlSelectionChannels& CachedChannels : CachedControlSelectionChannels)
	{
		const TSharedPtr<const ISequencer> Sequencer = CachedChannels.WeakSequencer.Pin();
		if (Sequencer.Get() == &InSequencer)
		{
			return &CachedChannels;
		}
	}

	return nullptr;
}

bool FControlRigSelectedChannelCache::EnumerateCachedChannelModelsForCurrentControlSelection(const ISequencer& InSequencer
	, const TFunctionRef<bool(const Sequencer::FViewModelPtr&)>& InCallback)
{
	const FCachedControlSelectionChannels* const CachedChannels = FindCachedControlSelectionChannels(InSequencer);
	if (!CachedChannels)
	{
		return false;
	}

	if (!DoesCachedControlRigSelectionStillMatch(*CachedChannels)
		|| !DoCachedControlRigSectionChannelsStillMatch(*CachedChannels))
	{
		return false;
	}

	// The movie scene signature covers sections, tracks and rigs added since the gather, which the snapshots above cannot see
	const UMovieScene* const MovieScene = CachedChannels->WeakMovieScene.Get();
	if (!MovieScene || MovieScene->GetSignature() != CachedChannels->MovieSceneSignature)
	{
		return false;
	}

	// A focus change swaps the scene without touching the old one's signature
	const UMovieSceneSequence* const FocusedSequence = InSequencer.GetFocusedMovieSceneSequence();
	if (!FocusedSequence || FocusedSequence->GetMovieScene() != MovieScene)
	{
		return false;
	}

	// A local pin buffer keeps re-entrant enumerations safe. A dead model means the tree changed under the cache, so
	// regather rather than replay an incomplete set.
	TArray<Sequencer::TViewModelPtr<Sequencer::FChannelModel>> PinnedChannelModels;
	if (!PinLiveChannelModels(CachedChannels->ChannelModels, /*bInDeadModelInvalidates=*/true, PinnedChannelModels))
	{
		return false;
	}

	InvokeCallbackOnChannelModels(PinnedChannelModels, InCallback);

	return true;
}

void FControlRigSelectedChannelCache::InvokeCallbackOnChannelModels(const TArray<Sequencer::TViewModelPtr<Sequencer::FChannelModel>>& InChannelModels
	, const TFunctionRef<bool(const Sequencer::FViewModelPtr&)>& InCallback)
{
	for (const Sequencer::TViewModelPtr<Sequencer::FChannelModel>& ChannelModel : InChannelModels)
	{
		if (!InCallback(ChannelModel))
		{
			return;
		}
	}
}

bool FControlRigSelectedChannelCache::IsLiveChannelModel(const Sequencer::TViewModelPtr<Sequencer::FChannelModel>& InChannelModel)
{
	return InChannelModel.IsValid() && InChannelModel->GetKeyArea().IsValid();
}

bool FControlRigSelectedChannelCache::PinLiveChannelModels(const TArray<Sequencer::TWeakViewModelPtr<Sequencer::FChannelModel>>& InChannelModels
	, const bool bInDeadModelInvalidates, TArray<Sequencer::TViewModelPtr<Sequencer::FChannelModel>>& OutPinnedChannelModels)
{
	OutPinnedChannelModels.Reserve(InChannelModels.Num());

	for (const Sequencer::TWeakViewModelPtr<Sequencer::FChannelModel>& WeakChannelModel : InChannelModels)
	{
		const Sequencer::TViewModelPtr<Sequencer::FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!IsLiveChannelModel(ChannelModel))
		{
			if (bInDeadModelInvalidates)
			{
				return false;
			}

			continue;
		}

		OutPinnedChannelModels.Add(ChannelModel);
	}

	return true;
}

void FControlRigSelectedChannelCache::EnumerateForCurrentControlSelection(const ISequencer& InSequencer
	, TFunctionRef<bool(const Sequencer::FViewModelPtr&)> InCallback)
{
	if (InSequencer.GetPlaybackStatus() == EMovieScenePlayerStatus::Scrubbing)
	{
		if (EnumerateCachedChannelModelsForCurrentControlSelection(InSequencer, InCallback))
		{
			return;
		}
	}

	CompactStaleEntries();

	FCachedControlSelectionChannels GatheredChannels = GatherChannelModelsForCurrentControlSelection(InSequencer);

	FCachedControlSelectionChannels* CachedChannels = FindCachedControlSelectionChannels(InSequencer);
	if (CachedChannels)
	{
		*CachedChannels = MoveTemp(GatheredChannels);
	}
	else
	{
		CachedChannels = &CachedControlSelectionChannels.Add_GetRef(MoveTemp(GatheredChannels));
	}

	// A local pin buffer keeps re-entrant enumerations safe
	TArray<Sequencer::TViewModelPtr<Sequencer::FChannelModel>> PinnedChannelModels;
	PinLiveChannelModels(CachedChannels->ChannelModels, /*bInDeadModelInvalidates=*/false, PinnedChannelModels);

	InvokeCallbackOnChannelModels(PinnedChannelModels, InCallback);
}

void FSequencerSimpleViewExtension::Register()
{
	AddSequencerToolbarMenuExtension();
	AddSequencerSimpleViewChannelFilters();
	AddAdditionalSelectedViewModels();
}

void FSequencerSimpleViewExtension::Unregister()
{
	RemoveSequencerToolbarMenuExtension();
	RemoveSequencerSimpleViewChannelFilters();
	RemoveAdditionalSelectedViewModels();
}

void FSequencerSimpleViewExtension::AddSequencerToolbarMenuExtension()
{
	if (!FModuleManager::Get().IsModuleLoaded(TEXT("ToolMenus")))
	{
		return;
	}

	UToolMenus* const ToolMenus = UToolMenus::Get();
	if (!ToolMenus)
	{
		return;
	}

	FToolMenuOwnerScoped OwnerScoped(SimpleViewControlRigToolbarOwner);

	UToolMenu* const ExtendedMenu = ToolMenus->ExtendMenu(TEXT("Sequencer.MainToolBar"));
	if (!ExtendedMenu)
	{
		return;
	}

	FToolMenuSection& Section = ExtendedMenu->FindOrAddSection(TEXT("SimpleView")
		, LOCTEXT("SimpleViewSection", "Simple View")
		, FToolMenuInsert(NAME_None, EToolMenuInsertType::Last));

	FToolMenuEntry& AnimLayersEntry = Section.AddDynamicEntry(TEXT("AnimLayers"), FNewToolMenuSectionDelegate::CreateStatic(&AddAnimLayersComboBox));
	AnimLayersEntry.WidgetData.StyleParams.VerticalAlignment = VAlign_Center;
	AnimLayersEntry.WidgetData.bNoPadding = true;
}

void FSequencerSimpleViewExtension::RemoveSequencerToolbarMenuExtension()
{
	if (!FModuleManager::Get().IsModuleLoaded(TEXT("ToolMenus")))
	{
		return;
	}

	UToolMenus* const ToolMenus = UToolMenus::Get();
	if (!ToolMenus)
	{
		return;
	}

	ToolMenus->UnregisterOwnerByName(SimpleViewControlRigToolbarOwner);
}

void FSequencerSimpleViewExtension::AddAnimLayersComboBox(FToolMenuSection& InSection)
{
	const USequencerToolMenuContext* const Context = InSection.FindContext<USequencerToolMenuContext>();
	if (!Context)
	{
		return;
	}

	const TSharedPtr<ISequencer> Sequencer = Context->WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const TWeakPtr<ISequencer> WeakSequencer = Context->WeakSequencer;

	if (!SupportsAnimLayerComboBox(WeakSequencer))
	{
		return;
	}

	const TSharedRef<SAnimLayerComboBox> AnimLayersComboBox = SNew(SAnimLayerComboBox, WeakSequencer)
		.Visibility(TAttribute<EVisibility>::CreateStatic(&GetAnimLayerComboBoxVisibility, WeakSequencer));

	const FText AnimLayersLabel = LOCTEXT("AnimLayersLabel", "Anim Layers");
	FToolMenuEntry AnimLayersEntry = FToolMenuEntry::InitWidget(TEXT("AnimLayerComboBox")
		, AnimLayersComboBox, AnimLayersLabel);
	AnimLayersEntry.StyleNameOverride = TEXT("SequencerToolbar");
	AnimLayersEntry.ToolTip = AnimLayersLabel;
	AnimLayersEntry.Icon = FSlateIcon(FControlRigEditorStyle::Get().GetStyleSetName(), TEXT("ControlRig.AnimLayers"));
	AnimLayersEntry.Visibility = TAttribute<EVisibility>::CreateStatic(&GetAnimLayerComboBoxVisibility, WeakSequencer);
	AnimLayersEntry.WidgetData.StyleParams.VerticalAlignment = VAlign_Center;
	AnimLayersEntry.WidgetData.bNoPadding = true;
	InSection.AddEntry(AnimLayersEntry);
}

bool FSequencerSimpleViewExtension::SupportsAnimLayerComboBox(const TWeakPtr<ISequencer> InWeakSequencer)
{
	const TSharedPtr<ISequencer> Sequencer = InWeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return false;
	}

	const UMovieSceneSequence* const RootSequence = Sequencer->GetRootMovieSceneSequence();
	return RootSequence && RootSequence->IsA<ULevelSequence>();
}

EVisibility FSequencerSimpleViewExtension::GetAnimLayerComboBoxVisibility(const TWeakPtr<ISequencer> InWeakSequencer)
{
	if (!SupportsAnimLayerComboBox(InWeakSequencer))
	{
		return EVisibility::Collapsed;
	}

	const auto Sequencer = InWeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return EVisibility::Collapsed;
	}

	return Sequencer->IsSimpleView() ? EVisibility::Visible : EVisibility::Collapsed;
}

void FSequencerSimpleViewExtension::AddSequencerSimpleViewChannelFilters()
{
	using namespace Sequencer::SimpleView;

	ChannelFilterDelegateHandle = FSequencerSimpleViewExtender::RegisterChannelFilter(&IsChannelVisibleForAnimLayers);
	AnimDetailsChannelFilterDelegateHandle = FSequencerSimpleViewExtender::RegisterChannelFilter(&IsChannelVisibleForAnimDetails);

	// The anim details channel filter depends on the anim details selection and its own setting, so let the simple view timeline recache its channels when either changes
	AnimDetailsSelectionChangedDelegateHandle = UAnimDetailsSelection::OnChanged().AddStatic(&OnAnimDetailsSelectionChanged);
	AnimDetailsSettingChangedDelegateHandle = ControlRigEditor::SAnimDetailsOptions::OnChanged().AddStatic(&OnAnimDetailsOptionChanged);
}

void FSequencerSimpleViewExtension::RemoveSequencerSimpleViewChannelFilters()
{
	using namespace Sequencer::SimpleView;

	FSequencerSimpleViewExtender::UnregisterChannelFilter(ChannelFilterDelegateHandle);
	FSequencerSimpleViewExtender::UnregisterChannelFilter(AnimDetailsChannelFilterDelegateHandle);

	UAnimDetailsSelection::OnChanged().Remove(AnimDetailsSelectionChangedDelegateHandle);
	ControlRigEditor::SAnimDetailsOptions::OnChanged().Remove(AnimDetailsSettingChangedDelegateHandle);
}

bool FSequencerSimpleViewExtension::IsChannelVisibleForAnimLayers(ISequencer& InSequencer, const Sequencer::FChannelModel& InChannelModel)
{
	const UAnimLayers* const AnimLayers = UAnimLayers::GetAnimLayers(&InSequencer);
	return AnimLayers ? ShouldChannelPassSectionToKeyFilter(*AnimLayers, InChannelModel) : true;
}

bool FSequencerSimpleViewExtension::IsChannelVisibleForAnimDetails(ISequencer& InSequencer, const Sequencer::FChannelModel& InChannelModel)
{
	if (!GetDefault<UAnimDetailsSettings>()->bSyncTimelineDisplay)
	{
		return true;
	}

	const FControlRigEditMode* const EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
	const UAnimDetailsProxyManager* const ProxyManager = EditMode ? EditMode->GetAnimDetailsProxyManager() : nullptr;
	if (!ProxyManager)
	{
		return true;
	}

	// Anim details only reflects the sequencer its proxy manager is assigned to
	if (ProxyManager->GetSequencer().Get() != &InSequencer)
	{
		return true;
	}

	// Without a selection there is nothing to sync the timeline to
	const UAnimDetailsSelection* const AnimDetailsSelection = ProxyManager->GetAnimDetailsSelection();
	if (!AnimDetailsSelection || AnimDetailsSelection->GetNumSelectedProperties() == 0)
	{
		return true;
	}

	return AnimDetailsSelection->IsChannelSelected(InChannelModel.GetSection(), InChannelModel.GetChannelName());
}

void FSequencerSimpleViewExtension::OnAnimDetailsSelectionChanged()
{
	if (GetDefault<UAnimDetailsSettings>()->bSyncTimelineDisplay)
	{
		Sequencer::SimpleView::FSequencerSimpleViewExtender::OnChannelFiltersChanged().Broadcast();
	}
}

void FSequencerSimpleViewExtension::OnAnimDetailsOptionChanged(const FName InPropertyName)
{
	// Recache both when the setting is turned on and off
	if (InPropertyName == GET_MEMBER_NAME_CHECKED(UAnimDetailsSettings, bSyncTimelineDisplay))
	{
		Sequencer::SimpleView::FSequencerSimpleViewExtender::OnChannelFiltersChanged().Broadcast();
	}
}

void FSequencerSimpleViewExtension::AddAdditionalSelectedViewModels()
{
	const TSharedRef<FControlRigSelectedChannelCache> SelectedChannelCache = MakeShared<FControlRigSelectedChannelCache>();

	AdditionalSelectedModelsDelegateHandle = Sequencer::SimpleView::FSequencerSimpleViewExtender::RegisterAdditionalSelectedModels(
		FOnEnumerateAdditionalSimpleViewSelectedModels::FDelegate::CreateLambda(
		[SelectedChannelCache](const ISequencer& InSequencer, TFunctionRef<bool(const Sequencer::FViewModelPtr&)> InCallback)
		{
			// Also keep channels for viewport-selected rig controls visible even if actor selection sync replaces the outliner selection.
			SelectedChannelCache->EnumerateForCurrentControlSelection(InSequencer, InCallback);
		}));
}

void FSequencerSimpleViewExtension::RemoveAdditionalSelectedViewModels()
{
	Sequencer::SimpleView::FSequencerSimpleViewExtender::UnregisterAdditionalSelectedModels(AdditionalSelectedModelsDelegateHandle);
}

} // UE::ControlRig::SimpleView

#undef LOCTEXT_NAMESPACE
