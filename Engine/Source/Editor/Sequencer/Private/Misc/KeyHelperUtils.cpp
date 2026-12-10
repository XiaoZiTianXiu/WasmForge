// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KeyHelperUtils.h"
#include "Channels/MovieSceneChannelEditorData.h"
#include "IKeyArea.h"
#include "ISequencer.h"
#include "ISequencerTrackEditor.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "MovieSceneTrack.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/Extensions/ITrackExtension.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "ScopedTransaction.h"
#include "Sequencer.h"
#include "SequencerCommonHelpers.h"
#include "SequencerMarkedFrameHelper.h"
#include "SequencerNodeTree.h"
#include "SequencerSelectedKey.h"
#include "Tracks/MovieScene3DTransformTrack.h"

#define LOCTEXT_NAMESPACE "KeyHelperUtils"

namespace UE::Sequencer::KeyHelperUtils
{

bool HasKeysAtTime(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels, const FFrameNumber InTime)
{
	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InChannelModels)
	{
		const TSharedPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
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
		if (KeyHandles.IsEmpty())
		{
			continue;
		}

		TArray<FFrameNumber> KeyTimes;
		KeyTimes.SetNumUninitialized(KeyHandles.Num());
		KeyArea->GetKeyTimes(KeyHandles, KeyTimes);

		for (const FFrameNumber KeyTime : KeyTimes)
		{
			if (KeyTime == InTime)
			{
				return true;
			}
		}
	}

	return false;
}

bool DeleteKeysAtTime(ISequencer& InSequencer, const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels, const FFrameNumber InTime)
{
	bool bChanged = false;

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InChannelModels)
	{
		const TSharedPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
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
			if (KeyTimes[KeyIndex] == InTime)
			{
				MatchingKeyHandles.Add(KeyHandles[KeyIndex]);
			}
		}

		if (MatchingKeyHandles.IsEmpty())
		{
			continue;
		}

		if (UMovieSceneSection* Section = ChannelModel->GetSection())
		{
			Section->Modify();
		}

		KeyArea->DeleteKeys(MatchingKeyHandles, InTime);
		bChanged = true;
	}

	if (bChanged)
	{
		InSequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}

	return bChanged;
}

bool HasKeyableChannelModels(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels)
{
	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InChannelModels)
	{
		const TSharedPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (ChannelModel.IsValid() && ChannelModel->GetKeyArea().IsValid())
		{
			return true;
		}
	}
	return false;
}

bool DoesChannelNameMatchTransformMask(const FName InChannelName, const EMovieSceneTransformChannel InChannel)
{
	if (InChannel == EMovieSceneTransformChannel::All || InChannel == EMovieSceneTransformChannel::AllTransform)
	{
		return true;
	}

	const FString ChannelName = InChannelName.ToString();

	auto HasAnyFlagsAndMatchesAnySuffix = [InChannel, &ChannelName]
		(const EMovieSceneTransformChannel InFlags, const TSet<FString>& InSuffixes)
	{
		if (!EnumHasAnyFlags(InChannel, InFlags))
		{
			return false;
		}

		for (const FString& Suffix : InSuffixes)
		{
			if (ChannelName == Suffix || ChannelName.EndsWith(Suffix))
			{
				return true;
			}
		}

		return false;
	};

	return HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::TranslationX, { TEXT("Location.X"), TEXT("Translation.X") })
		|| HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::TranslationY, { TEXT("Location.Y"), TEXT("Translation.Y") })
		|| HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::TranslationZ, { TEXT("Location.Z"), TEXT("Translation.Z") })
		|| HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::RotationX, { TEXT("Rotation.X"), TEXT("Rotation.Roll") })
		|| HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::RotationY, { TEXT("Rotation.Y"), TEXT("Rotation.Pitch") })
		|| HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::RotationZ, { TEXT("Rotation.Z"), TEXT("Rotation.Yaw") })
		|| HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::ScaleX, { TEXT("Scale.X") })
		|| HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::ScaleY, { TEXT("Scale.Y") })
		|| HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::ScaleZ, { TEXT("Scale.Z") })
		|| HasAnyFlagsAndMatchesAnySuffix(EMovieSceneTransformChannel::Weight, { TEXT("Weight") });
}

static bool IsTransformChannelModel(const TSharedPtr<FChannelModel>& InChannelModel, const EMovieSceneTransformChannel InChannel)
{
	if (!InChannelModel.IsValid())
	{
		return false;
	}

	const TViewModelPtr<ITrackExtension> TrackModel = InChannelModel->FindAncestorOfType<ITrackExtension>(/*bIncludeThis=*/true);
	if (!TrackModel.IsValid())
	{
		return false;
	}

	const TSharedPtr<ISequencerTrackEditor> TrackEditor = TrackModel->GetTrackEditor();

	return TrackEditor.IsValid()
		&& TrackEditor->HasTransformKeyBindings()
		&& InChannelModel->GetKeyArea().IsValid()
		&& DoesChannelNameMatchTransformMask(InChannelModel->GetChannelName(), InChannel);
}

TSet<TWeakViewModelPtr<FChannelModel>> GetTransformChannelModels(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels
	, const EMovieSceneTransformChannel InChannel)
{
	TSet<TWeakViewModelPtr<FChannelModel>> OutChannelModels;

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InChannelModels)
	{
		if (IsTransformChannelModel(WeakChannelModel.Pin(), InChannel))
		{
			OutChannelModels.Add(WeakChannelModel);
		}
	}

	return OutChannelModels;
}

bool HasAnyTransformChannelModels(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels
	, const EMovieSceneTransformChannel InChannel)
{
	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InChannelModels)
	{
		if (IsTransformChannelModel(WeakChannelModel.Pin(), InChannel))
		{
			return true;
		}
	}

	return false;
}

TSet<TWeakViewModelPtr<FChannelModel>> GetKeyableChannelModels(const TSet<TWeakViewModelPtr<IOutlinerExtension>>& InNodes)
{
	TSet<TWeakViewModelPtr<FChannelModel>> OutChannelModels;

	for (const TWeakViewModelPtr<IOutlinerExtension>& WeakNode : InNodes)
	{
		const TViewModelPtr<IOutlinerExtension> Node = WeakNode.Pin();
		if (!Node.IsValid())
		{
			continue;
		}

		TSet<TSharedPtr<FChannelModel>> Channels;
		SequencerHelpers::GetAllChannels(Node.AsModel(), Channels);

		for (const TSharedPtr<FChannelModel>& Channel : Channels)
		{
			if (!Channel.IsValid() || !Channel->GetKeyArea().IsValid())
			{
				continue;
			}

			const TViewModelPtr<IOutlinerExtension> LinkedOutlinerItem = Channel->GetLinkedOutlinerItem();
			if (LinkedOutlinerItem.IsValid() && LinkedOutlinerItem->IsFilteredOut())
			{
				continue;
			}

			OutChannelModels.Add(Channel);
		}
	}

	return OutChannelModels;
}

void CollectKeysRelativeToTime(const TSet<TWeakViewModelPtr<FChannelModel>>& InWeakChannelModels
	, const TRange<FFrameNumber>& InRange, TSet<FSequencerSelectedKey>& OutSelectedKeys)
{
	TArray<FKeyHandle> KeyHandles;

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InWeakChannelModels)
	{
		const TSharedPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel)
		{
			continue;
		}

		const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
		if (!KeyArea)
		{
			continue;
		}

		KeyHandles.Reset();
		KeyArea->GetKeyHandles(KeyHandles, InRange);
		
		if (KeyHandles.IsEmpty())
		{
			continue;
		}

		UMovieSceneSection* const Section = KeyArea->GetOwningSection();
		if (!Section)
		{
			continue;
		}

		for (const FKeyHandle KeyHandle : KeyHandles)
		{
			OutSelectedKeys.Add(FSequencerSelectedKey(*Section, ChannelModel, KeyHandle));
		}
	}
}

TViewModelPtr<FChannelModel> FindChannelModel(const FSequencerNodeTree& InNodeTree, const FChannelOwnerIdentity& InIdentity)
{
	const UMovieSceneSection* const Section = Cast<UMovieSceneSection>(InIdentity.WeakOwner.Get());
	const TSharedPtr<FSectionModel> SectionModel = Section ? InNodeTree.GetSectionModel(Section) : nullptr;
	// The undo buffer keeps a deleted section's model reachable through the storage map, so only a
	// model still under the root resolves
	if (!SectionModel.IsValid() || SectionModel->GetRoot() != InNodeTree.GetRootNode())
	{
		return nullptr;
	}

	for (const TViewModelPtr<FChannelModel>& Channel : SectionModel->GetDescendantsOfType<FChannelModel>())
	{
		if (Channel->GetChannelName() == InIdentity.ChannelName)
		{
			return Channel;
		}
	}

	return nullptr;
}

void ResolveCapturedRangeContents(const FSequencerNodeTree& InNodeTree
	, TConstArrayView<TPair<FChannelOwnerIdentity, FKeyHandle>> InKeys
	, TConstArrayView<TWeakObjectPtr<UMovieSceneSection>> InWeakSections
	, TSet<FSequencerSelectedKey>* const OutKeys
	, TSet<UMovieSceneSection*>* const OutSections)
{
	if (OutKeys)
	{
		OutKeys->Reserve(OutKeys->Num() + InKeys.Num());

		// Looked up fresh each update because the drag's own section moves can rebuild the row layout and replace the model
		TMap<FChannelOwnerIdentity, TViewModelPtr<FChannelModel>> ResolvedChannels;
		for (const TPair<FChannelOwnerIdentity, FKeyHandle>& Key : InKeys)
		{
			const TViewModelPtr<FChannelModel>* ResolvedChannel = ResolvedChannels.Find(Key.Key);
			if (!ResolvedChannel)
			{
				ResolvedChannel = &ResolvedChannels.Add(Key.Key, FindChannelModel(InNodeTree, Key.Key));
			}

			const TViewModelPtr<FChannelModel>& Channel = *ResolvedChannel;
			UMovieSceneSection* const Section = Channel.IsValid() ? Channel->GetSection() : nullptr;
			if (Section)
			{
				OutKeys->Add(FSequencerSelectedKey(*Section, Channel, Key.Value));
			}
		}
	}

	if (OutSections)
	{
		OutSections->Reserve(OutSections->Num() + InWeakSections.Num());

		const FViewModelPtr RootModel = InNodeTree.GetRootNode();
		for (const TWeakObjectPtr<UMovieSceneSection>& WeakSection : InWeakSections)
		{
			UMovieSceneSection* const Section = WeakSection.Get();
			if (!Section)
			{
				continue;
			}

			// The undo buffer keeps a deleted section alive, so only a section the tree still models moves
			const TSharedPtr<FSectionModel> SectionModel = InNodeTree.GetSectionModel(Section);
			if (SectionModel.IsValid() && SectionModel->GetRoot() == RootModel)
			{
				OutSections->Add(Section);
			}
		}
	}
}

bool TransformKeySelection(ISequencer& InSequencer
	, const TSet<FSequencerSelectedKey>& InKeys
	, const FFrameTime& InDeltaTime
	, const float InScale
	, const bool bInTransact)
{
	using namespace UE::Sequencer;

	if (InKeys.IsEmpty())
	{
		return false;
	}

	bool bAnythingChanged = false;

	const FFrameTime OriginTime = InSequencer.GetLocalTime().Time;
	const bool bApplyScale = (InScale != 0.f);

	TArray<FSequencerSelectedKey> SelectedKeys;
	SelectedKeys.Reserve(InKeys.Num());
	SelectedKeys.Append(InKeys.Array());
	if (SelectedKeys.IsEmpty())
	{
		return false;
	}

	FSelectedKeysByChannel KeysByChannel(MakeArrayView(SelectedKeys));

	if (KeysByChannel.SelectedChannels.IsEmpty())
	{
		return false;
	}

	TMap<UMovieSceneSection*, TRange<FFrameNumber>> SectionToNewBounds;
	TArray<TPair<FSelectedChannelInfo*, TArray<FFrameNumber>>> DeferredNewTimesByChannel;

	SectionToNewBounds.Reserve(KeysByChannel.SelectedChannels.Num());
	if (bApplyScale)
	{
		DeferredNewTimesByChannel.Reserve(KeysByChannel.SelectedChannels.Num());
	}

	auto UpdateSectionBounds = [&SectionToNewBounds]
		(UMovieSceneSection* InSection, FFrameTime InLowestFrameTime, FFrameTime InHighestFrameTime)
	{
		TRange<FFrameNumber>* NewSectionBounds = SectionToNewBounds.Find(InSection);
		if (!NewSectionBounds)
		{
			InSection->Modify();
			NewSectionBounds = &SectionToNewBounds.Add(InSection, InSection->GetRange());
		}
		*NewSectionBounds = TRange<FFrameNumber>::Hull(
			*NewSectionBounds,
			TRange<FFrameNumber>(InLowestFrameTime.GetFrame(), InHighestFrameTime.GetFrame() + 1)
		);
	};

	auto TransformTimesAndComputeBounds = [OriginTime, InDeltaTime, InScale, bApplyScale]
		(TArray<FFrameNumber>& InOutTimes) -> TPair<FFrameTime, FFrameTime>
	{
		check(!InOutTimes.IsEmpty());

		FFrameTime LowestFrameTime = InOutTimes[0];
		FFrameTime HighestFrameTime = InOutTimes[0];

		for (FFrameNumber& Time : InOutTimes)
		{
			const FFrameTime KeyTime = Time;

			Time = bApplyScale
				? (OriginTime + InDeltaTime + (KeyTime - OriginTime) * InScale).FloorToFrame()
				: (KeyTime + InDeltaTime).FloorToFrame();

			if (Time < LowestFrameTime)
			{
				LowestFrameTime = Time;
			}
			if (Time > HighestFrameTime)
			{
				HighestFrameTime = Time;
			}
		}

		return TPair<FFrameTime, FFrameTime>(LowestFrameTime, HighestFrameTime);
	};

	const FScopedTransaction TransformSelectionTransaction(LOCTEXT("TransformSelection_Transaction", "Transform Selection"), bInTransact);

	for (FSelectedChannelInfo& ChannelInfo : KeysByChannel.SelectedChannels)
	{
		if (!ChannelInfo.OwningSection || ChannelInfo.KeyHandles.IsEmpty())
		{
			continue;
		}

		UMovieSceneSection* const Section = ChannelInfo.OwningSection;
		// IsReadOnly also reports locked sections
		if (Section->IsReadOnly())
		{
			continue;
		}

		FMovieSceneChannel* const Channel = ChannelInfo.Channel.Get();
		if (!Channel)
		{
			continue;
		}

		TArray<FFrameNumber> ImmediateNewTimes;
		TArray<FFrameNumber>* NewTimes = &ImmediateNewTimes;
		if (bApplyScale)
		{
			DeferredNewTimesByChannel.Add(TPair<FSelectedChannelInfo*, TArray<FFrameNumber>>(&ChannelInfo, TArray<FFrameNumber>()));
			NewTimes = &DeferredNewTimesByChannel.Last().Value;
		}

		NewTimes->SetNum(ChannelInfo.KeyHandles.Num());
		Channel->GetKeyTimes(ChannelInfo.KeyHandles, *NewTimes);

		const TPair<FFrameTime, FFrameTime> Bounds = TransformTimesAndComputeBounds(*NewTimes);

		UpdateSectionBounds(Section, Bounds.Key, Bounds.Value);
		bAnythingChanged = true;

		if (!bApplyScale)
		{
			Channel->SetKeyTimes(ChannelInfo.KeyHandles, *NewTimes);
		}
	}

	if (bApplyScale)
	{
		for (TPair<FSelectedChannelInfo*, TArray<FFrameNumber>>& Pair : DeferredNewTimesByChannel)
		{
			FSelectedChannelInfo* const ChannelInfo = Pair.Key;
			if (!ChannelInfo || ChannelInfo->KeyHandles.IsEmpty())
			{
				continue;
			}

			FMovieSceneChannel* const Channel = ChannelInfo->Channel.Get();
			if (!Channel)
			{
				continue;
			}

			Channel->SetKeyTimes(ChannelInfo->KeyHandles, Pair.Value);
		}
	}

	for (TPair<UMovieSceneSection*, TRange<FFrameNumber>>& Pair : SectionToNewBounds)
	{
		Pair.Key->SetRange(Pair.Value);
	}

	for (TPair<UMovieSceneSection*, TRange<FFrameNumber>>& Pair : SectionToNewBounds)
	{
		if (UMovieSceneTrack* Track = Pair.Key->GetTypedOuter<UMovieSceneTrack>())
		{
			Track->OnSectionMoved(*Pair.Key, FMovieSceneSectionMovedParams(EPropertyChangeType::ValueSet));
		}
	}

	if (bAnythingChanged)
	{
		InSequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}

	return bAnythingChanged;
}

bool TransformSelectedOrRelativeKeys(ISequencer& InSequencer
	, const TSet<TWeakViewModelPtr<FChannelModel>>& InWeakChannels
	, const TSet<FSequencerSelectedKey>& InSelectedKeys
	, const FFrameTime InDeltaTime
	, const float InScale
	, const bool bInTransact)
{
	TSet<FSequencerSelectedKey> KeysToTransform = InSelectedKeys;

	if (KeysToTransform.IsEmpty())
	{
		const FFrameNumber ScrubFrame = InSequencer.GetLocalTime().Time.FloorToFrame();
		const TRange<FFrameNumber> Range(
			TRangeBound<FFrameNumber>::Exclusive(ScrubFrame),
			TRangeBound<FFrameNumber>::Open()
		);

		CollectKeysRelativeToTime(InWeakChannels, Range, KeysToTransform);
	}

	if (KeysToTransform.IsEmpty())
	{
		return false;
	}

	return TransformKeySelection(InSequencer, KeysToTransform, InDeltaTime, InScale, bInTransact);
}

bool TransformMarkedFrameSelection(FSequencer& InSequencer
	, const TSet<int32>& InMarkedFrames
	, const FFrameTime InDeltaTime
	, const float InScale)
{
	if (InMarkedFrames.IsEmpty())
	{
		return false;
	}

	const UMovieSceneSequence* const FocusedMovieSequence = InSequencer.GetFocusedMovieSceneSequence();
	if (!FocusedMovieSequence)
	{
		return false;
	}

	UMovieScene* const FocusedMovieScene = FocusedMovieSequence->GetMovieScene();
	if (!FocusedMovieScene)
	{
		return false;
	}

	if (!FSequencerMarkedFrameHelper::CanEditMarkedFrames(FocusedMovieScene, /*bInShowError=*/false))
	{
		return false;
	}

	const FFrameTime OriginTime = InSequencer.GetLocalTime().Time;
	const bool bApplyScale = (InScale != 0.f);
	const TArray<FMovieSceneMarkedFrame>& AllMarkedFrames = FocusedMovieScene->GetMarkedFrames();
	const FFrameNumber MinRangeLength = FSequencerMarkedFrameHelper::GetMinMarkRangeLength(*FocusedMovieScene);

	FocusedMovieScene->Modify();

	bool bAnythingChanged = false;

	for (const int32 MarkIndex : InMarkedFrames)
	{
		if (!AllMarkedFrames.IsValidIndex(MarkIndex))
		{
			continue;
		}

		const FMovieSceneMarkedFrame& MarkedFrame = AllMarkedFrames[MarkIndex];
		const FFrameTime MarkStartTime = MarkedFrame.GetStartFrame();
		const FFrameTime MarkEndTime = MarkedFrame.GetEndFrame();

		FFrameNumber NewStartTime = bApplyScale
			? (OriginTime + InDeltaTime + (MarkStartTime - OriginTime) * InScale).FloorToFrame()
			: (MarkStartTime + InDeltaTime).FloorToFrame();
		FFrameNumber NewEndTime = bApplyScale
			? (OriginTime + InDeltaTime + (MarkEndTime - OriginTime) * InScale).FloorToFrame()
			: (MarkEndTime + InDeltaTime).FloorToFrame();
		if (NewEndTime < NewStartTime)
		{
			Swap(NewStartTime, NewEndTime);
		}

		// Scaling can collapse the range. Hold it at the shared minimum width the resize surfaces
		// enforce, but never wider than it already was (a plain move must not widen a narrow range).
		if (MarkedFrame.IsRange())
		{
			const FFrameNumber MarkWidth = MarkEndTime.FrameNumber - MarkStartTime.FrameNumber;
			NewEndTime = FMath::Max(NewEndTime, NewStartTime + FMath::Min(MarkWidth, MinRangeLength));
		}

		if (MarkStartTime.FrameNumber != NewStartTime || MarkEndTime.FrameNumber != NewEndTime)
		{
			// The write fires the marked-frame-changed event for its subscribers
			InSequencer.SetMarkedFrame(MarkIndex, NewStartTime, NewEndTime);
			bAnythingChanged = true;
		}
	}

	// The moves above deliberately do not sort so the indices in InMarkedFrames stay stable.
	// Restore sort order and remap the selection now that they have all been consumed.
	if (bAnythingChanged)
	{
		const bool bOrderChanged = InSequencer.SortMarkedFramesAndRemapSelection();
		InSequencer.NotifyMarkedFramesSorted(bOrderChanged);
	}

	return bAnythingChanged;
}

bool ContainsImmovableSection(const FMovieSceneSectionGroup& InSectionGroup)
{
	for (const TWeakObjectPtr<UMovieSceneSection>& WeakSection : InSectionGroup)
	{
		const UMovieSceneSection* const Section = WeakSection.Get();
		// IsReadOnly also reports locked sections
		if (Section && Section->IsReadOnly())
		{
			return true;
		}
	}

	return false;
}

TSet<UMovieSceneSection*> GetMovableSectionSet(const TSet<UMovieSceneSection*>& InSections)
{
	TSet<UMovieSceneSection*> MovableSections;
	MovableSections.Reserve(InSections.Num());

	for (UMovieSceneSection* const Section : InSections)
	{
		// A locked or read-only selected section cannot move, so skip it. Moving grouped partners
		// while it stays put would break the alignment grouping exists to maintain.
		if (!Section || Section->IsReadOnly())
		{
			continue;
		}

		if (const UMovieScene* const MovieScene = Section->GetTypedOuter<UMovieScene>())
		{
			if (const FMovieSceneSectionGroup* const SectionGroup = MovieScene->GetSectionGroup(*Section))
			{
				// A group moves as one. When any member cannot move, skip the whole group, including
				// this selected section, so the group's alignment is preserved.
				if (ContainsImmovableSection(*SectionGroup))
				{
					continue;
				}

				// ContainsImmovableSection already vetted the group members, so only the weak
				// pointers still need resolving
				for (const TWeakObjectPtr<UMovieSceneSection>& WeakGroupedSection : *SectionGroup)
				{
					if (UMovieSceneSection* const GroupedSection = WeakGroupedSection.Get())
					{
						MovableSections.Add(GroupedSection);
					}
				}
			}
		}

		MovableSections.Add(Section);
	}

	return MovableSections;
}

bool TransformSectionSelection(ISequencer& InSequencer
	, const TSet<UMovieSceneSection*>& InSections
	, const FFrameTime InDeltaTime
	, const float InScale
	, const bool bInTransact)
{
	if (InSections.IsEmpty())
	{
		return false;
	}

	TSet<UMovieSceneSection*> SectionsToTransform = GetMovableSectionSet(InSections);

	if (SectionsToTransform.IsEmpty())
	{
		return false;
	}

	const FScopedTransaction TransformSelectionTransaction(LOCTEXT("TransformSelection_Transaction", "Transform Selection"), bInTransact);
	const FFrameTime OriginTime = InSequencer.GetLocalTime().Time;
	const bool bScaleSection = !FMath::IsNearlyEqual(InScale, 1.f);

	auto TransformFrame = [OriginTime, InDeltaTime, InScale](FFrameTime InTime) -> FFrameNumber
	{
		return (OriginTime + InDeltaTime + (InTime - OriginTime) * InScale).FloorToFrame();
	};

	bool bAnythingChanged = false;
	EMovieSceneSectionMovedResult SectionMovedResult = EMovieSceneSectionMovedResult::None;
	TSet<UMovieSceneTrack*> Tracks;

	for (UMovieSceneSection* Section : SectionsToTransform)
	{
		if (!Section)
		{
			continue;
		}

		const TRange<FFrameNumber> InitialRange = Section->GetRange();
		bool bSectionChanged = false;

		if (!bScaleSection)
		{
			const FFrameNumber DeltaFrame = InDeltaTime.FloorToFrame();
			if (DeltaFrame != 0)
			{
				Section->MoveSection(DeltaFrame);
			}

			bSectionChanged = Section->GetRange() != InitialRange;
		}
		else
		{
			TOptional<FFrameNumber> NewStartFrame;
			TOptional<FFrameNumber> NewEndFrame;

			if (InitialRange.GetLowerBound().IsClosed())
			{
				NewStartFrame = TransformFrame(InitialRange.GetLowerBoundValue());
			}
			if (InitialRange.GetUpperBound().IsClosed())
			{
				NewEndFrame = TransformFrame(InitialRange.GetUpperBoundValue());
			}

			TRange<FFrameNumber> NewRange = InitialRange;

			if (NewStartFrame.IsSet())
			{
				NewRange.SetLowerBoundValue(NewStartFrame.GetValue());
			}
			if (NewEndFrame.IsSet())
			{
				NewRange.SetUpperBoundValue(NewEndFrame.GetValue());
			}

			if (NewRange.IsEmpty() || NewRange.IsDegenerate())
			{
				continue;
			}

			Section->Modify();

			const FFrameNumber OldStartFrame = Section->HasStartFrame() ? Section->GetInclusiveStartFrame() : 0;

			FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();
			for (const FMovieSceneChannelEntry& Entry : ChannelProxy.GetAllEntries())
			{
				TArrayView<FMovieSceneChannel* const> Channels = Entry.GetChannels();
				TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry.GetMetaData();

				for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
				{
					FMovieSceneChannel* const Channel = Channels[ChannelIndex];
					if (!Channel)
					{
						continue;
					}

					TArray<FKeyHandle> KeyHandles;
					TArray<FFrameNumber> KeyTimes;
					Channel->GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, &KeyHandles);
					if (KeyHandles.IsEmpty())
					{
						continue;
					}

					const bool bRelativeToSection = Section->HasStartFrame() && MetaData.IsValidIndex(ChannelIndex) && MetaData[ChannelIndex].bRelativeToSection;
					const FFrameNumber NewStartFrameValue = NewStartFrame.Get(OldStartFrame);
					TArray<FFrameNumber> NewKeyTimes = KeyTimes;

					for (FFrameNumber& KeyTime : NewKeyTimes)
					{
						const FFrameNumber AbsoluteKeyTime = bRelativeToSection ? OldStartFrame + KeyTime : KeyTime;
						const FFrameNumber NewAbsoluteKeyTime = TransformFrame(AbsoluteKeyTime);
						KeyTime = bRelativeToSection ? NewAbsoluteKeyTime - NewStartFrameValue : NewAbsoluteKeyTime;
					}

					if (NewKeyTimes != KeyTimes)
					{
						Channel->SetKeyTimes(KeyHandles, NewKeyTimes);
						bSectionChanged = true;
					}
				}
			}

			if (NewRange != InitialRange)
			{
				Section->SetRange(NewRange);
				bSectionChanged = true;
			}
		}

		bAnythingChanged |= bSectionChanged;

		if (bSectionChanged)
		{
			if (UMovieSceneTrack* const Track = Section->GetTypedOuter<UMovieSceneTrack>())
			{
				SectionMovedResult |= Track->OnSectionMoved(*Section, FMovieSceneSectionMovedParams(EPropertyChangeType::ValueSet));
				Tracks.Add(Track);
			}
		}
	}

	for (UMovieSceneTrack* const Track : Tracks)
	{
		Track->UpdateEasing();
	}

	if (bAnythingChanged)
	{
		const EMovieSceneDataChangeType DataChangeType = EnumHasAnyFlags(SectionMovedResult, EMovieSceneSectionMovedResult::SectionsChanged)
			? EMovieSceneDataChangeType::MovieSceneStructureItemsChanged
			: EMovieSceneDataChangeType::TrackValueChanged;
		InSequencer.NotifyMovieSceneDataChanged(DataChangeType);
	}

	return bAnythingChanged;
}

bool SetKeyTimes(const FSelectedKeysByChannel& InKeysByChannel, const FFrameNumber InNewTime)
{
	bool bAnythingChanged = false;
	TSet<UMovieSceneSection*> ModifiedSections;
	TArray<FFrameNumber> NewTimes;

	for (const FSelectedChannelInfo& ChannelInfo : InKeysByChannel.SelectedChannels)
	{
		FMovieSceneChannel* const Channel = ChannelInfo.Channel.Get();
		UMovieSceneSection* const Section = ChannelInfo.OwningSection;
		if (!Channel || !Section || Section->IsReadOnly() || ChannelInfo.KeyHandles.IsEmpty())
		{
			continue;
		}

		if (!ModifiedSections.Contains(Section))
		{
			if (!Section->TryModify())
			{
				continue;
			}
			ModifiedSections.Add(Section);
		}

		// Key times are stored relative to the section's key offset, so apply it the way
		// IKeyArea::SetKeyTimes does (the section range is still expanded to the un-offset time).
		const FMovieSceneChannelMetaData* const MetaData = ChannelInfo.Channel.GetMetaData();
		const FFrameNumber KeyOffset = MetaData ? MetaData->GetOffsetTime(Section) : FFrameNumber(0);

		NewTimes.Reset(ChannelInfo.KeyHandles.Num());
		NewTimes.Init(InNewTime - KeyOffset, ChannelInfo.KeyHandles.Num());
		Channel->SetKeyTimes(ChannelInfo.KeyHandles, NewTimes);

		Section->ExpandToFrame(InNewTime);

		bAnythingChanged = true;
	}

	return bAnythingChanged;
}

bool SnapKeyTimes(const FSelectedKeysByChannel& InKeysByChannel, const FFrameRate& InTickResolution, const FFrameRate& InDisplayRate)
{
	bool bAnythingChanged = false;
	TSet<UMovieSceneSection*> ModifiedSections;
	TArray<FFrameNumber> KeyTimes;

	for (const FSelectedChannelInfo& ChannelInfo : InKeysByChannel.SelectedChannels)
	{
		FMovieSceneChannel* const Channel = ChannelInfo.Channel.Get();
		UMovieSceneSection* const Section = ChannelInfo.OwningSection;
		if (!Channel || !Section || Section->IsReadOnly() || ChannelInfo.KeyHandles.IsEmpty())
		{
			continue;
		}

		if (!ModifiedSections.Contains(Section))
		{
			if (!Section->TryModify())
			{
				continue;
			}
			ModifiedSections.Add(Section);
		}

		// Key times are stored relative to the section's key offset; snap in the displayed (offset-applied)
		// time and store back relative to the offset, matching IKeyArea::Get/SetKeyTimes.
		const FMovieSceneChannelMetaData* const MetaData = ChannelInfo.Channel.GetMetaData();
		const FFrameNumber KeyOffset = MetaData ? MetaData->GetOffsetTime(Section) : FFrameNumber(0);

		KeyTimes.Reset(ChannelInfo.KeyHandles.Num());
		KeyTimes.SetNum(ChannelInfo.KeyHandles.Num());
		Channel->GetKeyTimes(ChannelInfo.KeyHandles, KeyTimes);

		for (FFrameNumber& Time : KeyTimes)
		{
			// Round to the nearest display-rate frame, then back to tick resolution.
			const FFrameNumber DisplayTime = Time + KeyOffset;
			const FFrameNumber PlayFrame = FFrameRate::TransformTime(DisplayTime, InTickResolution, InDisplayRate).RoundToFrame();
			const FFrameNumber SnappedTime = FFrameRate::TransformTime(PlayFrame, InDisplayRate, InTickResolution).RoundToFrame();
			Time = SnappedTime - KeyOffset;
		}

		Channel->SetKeyTimes(ChannelInfo.KeyHandles, KeyTimes);

		bAnythingChanged = true;
	}

	return bAnythingChanged;
}

} // namespace UE::Sequencer::KeyHelperUtils

#undef LOCTEXT_NAMESPACE
