// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolableTimeline/ToolableTimelineClipboard.h"
#include "IKeyArea.h"
#include "MVVM/Extensions/IObjectBindingExtension.h"
#include "MVVM/Extensions/ITrackExtension.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "Sequencer.h"
#include "SequencerClipboardReconciler.h"
#include "SequencerCommonHelpers.h"
#include "SequencerSelectedKey.h"
#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimeline/ToolableTimeSliderController.h"

namespace UE::Sequencer::ToolableTimelineClipboard
{

bool FToolableTimelineChannelClipboardIdentifier::operator==(const FToolableTimelineChannelClipboardIdentifier& InOther) const
{
	return Section == InOther.Section
		&& OwningObject == InOther.OwningObject
		&& ObjectBindingGuid == InOther.ObjectBindingGuid
		&& TrackClassName == InOther.TrackClassName
		&& ChannelName == InOther.ChannelName;
}

bool FToolableTimelineClipboard::IsEmpty() const
{
	return Entries.IsEmpty();
}

/** Cached clipboard operation context for a single validated channel. */
struct FClipboardChannelContext
{
	TSharedPtr<FChannelModel> ChannelModel;
	UMovieSceneSection* Section = nullptr;
	TSharedPtr<IKeyArea> KeyArea;
};

static bool TryMakeClipboardChannelContext(const TSharedPtr<FChannelModel>& InChannelModel
	, const bool bInRequireWritableSection, FClipboardChannelContext& OutContext)
{
	if (!InChannelModel.IsValid())
	{
		return false;
	}

	UMovieSceneSection* const Section = InChannelModel->GetSection();
	if (!Section || (bInRequireWritableSection && Section->IsReadOnly()))
	{
		return false;
	}

	const TSharedPtr<IKeyArea> KeyArea = InChannelModel->GetKeyArea();
	if (!KeyArea.IsValid())
	{
		return false;
	}

	OutContext.ChannelModel = InChannelModel;
	OutContext.Section = Section;
	OutContext.KeyArea = KeyArea;

	return true;
}

template<typename TCallback>
static void EnumerateClipboardChannels(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels
	, const bool bInRequireWritableSection, TCallback&& InCallback)
{
	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InChannelModels)
	{
		FClipboardChannelContext Context;
		if (TryMakeClipboardChannelContext(WeakChannelModel.Pin(), bInRequireWritableSection, Context))
		{
			InCallback(Context);
		}
	}
}

/** Returns whether a key source excludes keys that sit on a read-only section */
static bool RequiresWritableSection(const EKeySource InKeySource)
{
	return InKeySource == EKeySource::Removable;
}

/** Returns the channel models a key source draws from when no keys are explicitly selected */
static const TSet<TWeakViewModelPtr<FChannelModel>>& GetSourceChannelModels(const ToolableTimeline::FToolableTimeline& InTimeline
	, const EKeySource InKeySource)
{
	return InKeySource == EKeySource::Removable
		? InTimeline.GetFilteredChannelModelsToKey()
		: InTimeline.GetChannelModels();
}

template<typename TCallback>
static void EnumerateKeysByChannel(const TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>>& InKeysByChannel, TCallback&& InCallback)
{
	for (const TPair<TSharedPtr<FChannelModel>, TArray<FKeyHandle>>& Pair : InKeysByChannel)
	{
		const TSharedPtr<FChannelModel>& ChannelModel = Pair.Key;
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		const TArray<FKeyHandle>& KeyHandles = Pair.Value;
		if (KeyHandles.IsEmpty())
		{
			continue;
		}

		InCallback(ChannelModel, KeyHandles);
	}
}

/** Groups the timeline's selected keys by their owning channel model */
static TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>> GetSelectedKeysByChannel(const ToolableTimeline::FToolableTimeline& InTimeline
	, const EKeySource InKeySource)
{
	TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>> OutKeysByChannel;

	for (const FSequencerSelectedKey& SelectedKey : InTimeline.GetKeySelection().GetSelectedKeys())
	{
		FClipboardChannelContext Context;
		if (!TryMakeClipboardChannelContext(SelectedKey.WeakChannel.Pin(), RequiresWritableSection(InKeySource), Context))
		{
			continue;
		}

		OutKeysByChannel.FindOrAdd(Context.ChannelModel).Add(SelectedKey.KeyHandle);
	}

	return OutKeysByChannel;
}

static UMovieSceneTrack* GetChannelTrack(const FChannelModel& InChannelModel)
{
	if (const TViewModelPtr<ITrackExtension> TrackModel = InChannelModel.FindAncestorOfType<ITrackExtension>(true))
	{
		return TrackModel->GetTrack();
	}

	if (const UMovieSceneSection* const Section = InChannelModel.GetSection())
	{
		return Section->GetTypedOuter<UMovieSceneTrack>();
	}

	return nullptr;
}

static FToolableTimelineChannelClipboardIdentifier BuildChannelClipboardIdentifier(const FChannelModel& InChannelModel)
{
	FToolableTimelineChannelClipboardIdentifier Identifier;
	Identifier.Section = InChannelModel.GetSection();
	Identifier.OwningObject = InChannelModel.GetOwningObject();
	Identifier.ObjectBindingGuid = GetObjectBindingGuid(InChannelModel);
	Identifier.ChannelName = InChannelModel.GetKeyArea().IsValid()
		? InChannelModel.GetKeyArea()->GetName() : NAME_None;

	if (const UMovieSceneTrack* Track = GetChannelTrack(InChannelModel))
	{
		Identifier.TrackClassName = Track->GetClass()->GetFName();
	}

	return Identifier;
}

static bool DoesClipboardIdentifierMatchChannel(const FToolableTimelineChannelClipboardIdentifier& InIdentifier, const FChannelModel& InChannelModel)
{
	return InIdentifier == BuildChannelClipboardIdentifier(InChannelModel);
}

/** Groups the keys sitting on the scrub head frame, across the key source's channel models, by channel model */
static TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>> GetScrubFrameKeysByChannel(const ToolableTimeline::FToolableTimeline& InTimeline
	, const EKeySource InKeySource)
{
	const TRange<FFrameNumber> ScrubRange = InTimeline.GetTimeSliderController()->GetScrubWholeFrameRange();

	TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>> OutKeysByChannel;

	EnumerateClipboardChannels(GetSourceChannelModels(InTimeline, InKeySource), RequiresWritableSection(InKeySource)
		, [&OutKeysByChannel, &ScrubRange](const FClipboardChannelContext& InContext)
		{
			TArray<FKeyHandle> KeyHandles;
			InContext.KeyArea->GetKeyHandles(KeyHandles, ScrubRange);

			if (!KeyHandles.IsEmpty())
			{
				OutKeysByChannel.Add(InContext.ChannelModel, MoveTemp(KeyHandles));
			}
		});

	return OutKeysByChannel;
}

/** Groups the keys a clipboard operation should act on, which is the selection when there is one */
static TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>> GetKeysByChannelForClipboardOperation(const ToolableTimeline::FToolableTimeline& InTimeline
	, const EKeySource InKeySource)
{
	const TSet<FSequencerSelectedKey>& SelectedKeys = InTimeline.GetKeySelection().GetSelectedKeys();
	return SelectedKeys.IsEmpty()
		? GetScrubFrameKeysByChannel(InTimeline, InKeySource)
		: GetSelectedKeysByChannel(InTimeline, InKeySource);
}

static TOptional<FFrameNumber> FindCopyRelativeTime(const TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>>& InKeysByChannel)
{
	TOptional<FFrameNumber> CopyRelativeTo;

	EnumerateKeysByChannel(InKeysByChannel, [&CopyRelativeTo]
		(const TSharedPtr<FChannelModel>& InChannelModel, const TArray<FKeyHandle>& InKeyHandles)
		{
			const TSharedPtr<IKeyArea> KeyArea = InChannelModel->GetKeyArea();
			if (!KeyArea.IsValid())
			{
				return;
			}

			TArray<FFrameNumber> KeyTimes;
			KeyTimes.SetNumUninitialized(InKeyHandles.Num());
			KeyArea->GetKeyTimes(InKeyHandles, KeyTimes);

			for (const FFrameNumber KeyTime : KeyTimes)
			{
				CopyRelativeTo = CopyRelativeTo.IsSet()
					? TOptional<FFrameNumber>(FMath::Min(CopyRelativeTo.GetValue(), KeyTime))
					: TOptional<FFrameNumber>(KeyTime);
			}
		});

	return CopyRelativeTo;
}

static const FMovieSceneClipboardKeyTrack* FindSingleKeyTrack(const FMovieSceneClipboard& InClipboard)
{
	const FMovieSceneClipboardKeyTrack* KeyTrack = nullptr;

	for (const TArray<FMovieSceneClipboardKeyTrack>& Group : InClipboard.GetKeyTrackGroups())
	{
		for (const FMovieSceneClipboardKeyTrack& Track : Group)
		{
			if (KeyTrack)
			{
				return nullptr;
			}

			KeyTrack = &Track;
		}
	}

	return KeyTrack;
}

TOptional<FGuid> GetObjectBindingGuid(const FChannelModel& InChannelModel)
{
	const TViewModelPtr<IObjectBindingExtension> ObjectBinding = InChannelModel.FindAncestorOfType<IObjectBindingExtension>(true);
	return ObjectBinding.IsValid() ? ObjectBinding->GetObjectGuid() : TOptional<FGuid>();
}

TSet<FGuid> GetObjectBindingGuidsFromChannelModels(const TSet<TWeakViewModelPtr<FChannelModel>>& InChannelModels)
{
	TSet<FGuid> OutObjectBindingGuids;

	for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InChannelModels)
	{
		const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			continue;
		}

		if (const TOptional<FGuid> ObjectBindingGuid = GetObjectBindingGuid(*ChannelModel))
		{
			OutObjectBindingGuids.Add(ObjectBindingGuid.GetValue());
		}
	}

	return OutObjectBindingGuids;
}

bool HasAnyKeysForClipboardOperation(const ToolableTimeline::FToolableTimeline& InTimeline, const EKeySource InKeySource)
{
	const TSet<FSequencerSelectedKey>& SelectedKeys = InTimeline.GetKeySelection().GetSelectedKeys();
	if (!SelectedKeys.IsEmpty())
	{
		const bool bRequireWritableSection = RequiresWritableSection(InKeySource);

		for (const FSequencerSelectedKey& SelectedKey : SelectedKeys)
		{
			FClipboardChannelContext Context;
			if (TryMakeClipboardChannelContext(SelectedKey.WeakChannel.Pin(), bRequireWritableSection, Context))
			{
				return true;
			}
		}

		return false;
	}

	const TRange<FFrameNumber> KeyRange = InTimeline.GetTimeSliderController()->GetScrubWholeFrameRange();

	bool bHasAnyKeys = false;

	EnumerateClipboardChannels(GetSourceChannelModels(InTimeline, InKeySource), RequiresWritableSection(InKeySource)
		, [&bHasAnyKeys, &KeyRange](const FClipboardChannelContext& InContext)
		{
			if (bHasAnyKeys)
			{
				return;
			}

			TArray<FKeyHandle> KeyHandles;
			InContext.KeyArea->GetKeyHandles(KeyHandles, KeyRange);

			bHasAnyKeys = !KeyHandles.IsEmpty();
		});

	return bHasAnyKeys;
}

TSharedPtr<FToolableTimelineClipboard> BuildClipboardFromTimelineKeys(const ToolableTimeline::FToolableTimeline& InTimeline
	, const FSequencer& InSequencer
	, const EKeySource InKeySource)
{
	const TMap<TSharedPtr<FChannelModel>, TArray<FKeyHandle>> KeysByChannel =
		GetKeysByChannelForClipboardOperation(InTimeline, InKeySource);
	if (KeysByChannel.IsEmpty())
	{
		return nullptr;
	}

	const TOptional<FFrameNumber> CopyRelativeTo = FindCopyRelativeTime(KeysByChannel);
	if (!CopyRelativeTo.IsSet())
	{
		return nullptr;
	}

	const TSharedPtr<FToolableTimelineClipboard> Clipboard = MakeShared<FToolableTimelineClipboard>();

	EnumerateKeysByChannel(KeysByChannel, [&Clipboard, &CopyRelativeTo, &InSequencer]
		(const TSharedPtr<FChannelModel>& InChannelModel, const TArray<FKeyHandle>& InKeyHandles)
		{
			const TSharedPtr<IKeyArea> KeyArea = InChannelModel->GetKeyArea();
			if (!KeyArea.IsValid())
			{
				return;
			}

			FMovieSceneClipboardBuilder Builder;
			KeyArea->CopyKeys(Builder, InKeyHandles);

			FMovieSceneClipboard ChannelClipboard = Builder.Commit(CopyRelativeTo);
			if (ChannelClipboard.GetKeyTrackGroups().Num() == 0)
			{
				return;
			}

			ChannelClipboard.GetEnvironment().TickResolution = InSequencer.GetFocusedTickResolution();
			ChannelClipboard.GetEnvironment().TimeTransform = InSequencer.GetFocusedMovieSceneSequenceTransform().LinearTransform;

			FToolableTimelineClipboardEntry& Entry = Clipboard->Entries.AddDefaulted_GetRef();
			Entry.Identifier = BuildChannelClipboardIdentifier(*InChannelModel);
			Entry.Clipboard = MoveTemp(ChannelClipboard);
		});

	return Clipboard->IsEmpty() ? nullptr : Clipboard;
}

static TMultiMap<FName, TSharedPtr<FChannelModel>> BuildCandidateChannelsByName(const ToolableTimeline::FToolableTimeline& InTimeline)
{
	TMultiMap<FName, TSharedPtr<FChannelModel>> ChannelsByName;

	// A clipboard entry matches on its own section, so the destination is already pinned to the channel the
	// keys came from and the registered channel filters cannot route it anywhere else. Narrowing the
	// candidates would only drop entries, which loses the keys a cut already deleted.
	EnumerateClipboardChannels(InTimeline.GetChannelModels(), true
		, [&ChannelsByName](const FClipboardChannelContext& InContext)
		{
			ChannelsByName.Add(InContext.KeyArea->GetName(), InContext.ChannelModel);
		});

	return ChannelsByName;
}

static TSharedPtr<FChannelModel> FindMatchingDestinationChannel(const TMultiMap<FName, TSharedPtr<FChannelModel>>& InChannelsByName
	, const FToolableTimelineClipboardEntry& InEntry)
{
	TArray<TSharedPtr<FChannelModel>> CandidateChannels;
	InChannelsByName.MultiFind(InEntry.Identifier.ChannelName, CandidateChannels);

	const TSharedPtr<FChannelModel>* const MatchingChannel = CandidateChannels.FindByPredicate(
		[&InEntry](const TSharedPtr<FChannelModel>& CandidateChannel)
		{
			return CandidateChannel.IsValid() && DoesClipboardIdentifierMatchChannel(InEntry.Identifier, *CandidateChannel);
		});

	return MatchingChannel ? *MatchingChannel : nullptr;
}

bool CanPasteClipboardIntoCachedChannels(const ToolableTimeline::FToolableTimeline& InTimeline, const FToolableTimelineClipboard& InClipboard)
{
	if (InClipboard.IsEmpty())
	{
		return false;
	}

	const TMultiMap<FName, TSharedPtr<FChannelModel>> ChannelsByName = BuildCandidateChannelsByName(InTimeline);
	for (const FToolableTimelineClipboardEntry& Entry : InClipboard.Entries)
	{
		if (FindMatchingDestinationChannel(ChannelsByName, Entry).IsValid() && FindSingleKeyTrack(Entry.Clipboard))
		{
			return true;
		}
	}

	return false;
}

bool PasteClipboardIntoCachedChannels(ToolableTimeline::FToolableTimeline& InTimeline, FSequencer& InSequencer, const FToolableTimelineClipboard& InClipboard)
{
	TSet<FSequencerSelectedKey> PastedKeys;
	const TMultiMap<FName, TSharedPtr<FChannelModel>> ChannelsByName = BuildCandidateChannelsByName(InTimeline);

	FSequencerPasteEnvironment PasteEnvironment;
	PasteEnvironment.TickResolution = InSequencer.GetFocusedTickResolution();
	PasteEnvironment.CardinalTime = InSequencer.GetLocalTime().Time;
	PasteEnvironment.TimeTransform = InSequencer.GetFocusedMovieSceneSequenceTransform().LinearTransform;
	PasteEnvironment.OnKeyPasted = [&PastedKeys](const FKeyHandle InHandle, const TSharedPtr<FChannelModel>& InChannel)
		{
			if (InChannel.IsValid())
			{
				if (UMovieSceneSection* const Section = InChannel->GetSection())
				{
					PastedKeys.Add(FSequencerSelectedKey(*Section, InChannel, InHandle));
				}
			}
		};

	bool bAnythingPasted = false;

	for (const FToolableTimelineClipboardEntry& Entry : InClipboard.Entries)
	{
		const TSharedPtr<FChannelModel> MatchingChannel = FindMatchingDestinationChannel(ChannelsByName, Entry);
		if (!MatchingChannel.IsValid())
		{
			continue;
		}

		const TSharedPtr<IKeyArea> KeyArea = MatchingChannel->GetKeyArea();
		if (!KeyArea.IsValid())
		{
			continue;
		}

		const FMovieSceneClipboardKeyTrack* const SourceKeyTrack = FindSingleKeyTrack(Entry.Clipboard);
		if (!SourceKeyTrack)
		{
			continue;
		}

		const TArray<FKeyHandle> NewlyPastedKeys = KeyArea->PasteKeys(*SourceKeyTrack, Entry.Clipboard.GetEnvironment(), PasteEnvironment);
		if (NewlyPastedKeys.IsEmpty())
		{
			continue;
		}

		bAnythingPasted = true;
	}

	if (bAnythingPasted)
	{
		// Pasting adds keys without overwriting, so a paste on top of an existing key leaves a duplicate at
		// that time. Route the pasted keys through the shared duplicate-key removal so paste merges onto
		// existing keys (the pasted key is kept, overlapping originals are removed). Full view gets this
		// cleanup for free when the pasted keys are later deselected, but simple view keeps the Sequencer
		// key selection empty, so that path never runs - do it explicitly here.
		TArray<FKeyHandle> PastedKeyHandles;
		PastedKeyHandles.Reserve(PastedKeys.Num());
		TMap<FKeyHandle, TSharedPtr<FChannelModel>> PastedKeyToChannel;

		for (const FSequencerSelectedKey& PastedKey : PastedKeys)
		{
			if (const TSharedPtr<FChannelModel> Channel = PastedKey.WeakChannel.Pin())
			{
				PastedKeyHandles.AddUnique(PastedKey.KeyHandle);
				PastedKeyToChannel.Add(PastedKey.KeyHandle, Channel);
			}
		}

		SequencerHelpers::RemoveDuplicateKeys(MakeArrayView(PastedKeyHandles)
			, [&PastedKeyToChannel](FKeyHandle InKeyHandle) -> TViewModelPtr<FChannelModel>
			{
				return PastedKeyToChannel.FindRef(InKeyHandle);
			});

		InTimeline.GetKeySelection().SetSelectedKeys(PastedKeys, true);
	}

	return bAnythingPasted;
}

} // namespace UE::Sequencer::ToolableTimelineClipboard
