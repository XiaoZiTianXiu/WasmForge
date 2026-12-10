// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/ParallelFor.h"
#include "ChannelKeyRangeCache.h"
#include "IKeyArea.h"
#include "ISequencer.h"
#include "Math/Range.h"
#include "MovieSceneSection.h"
#include "MovieSceneTimeHelpers.h"
#include "MVVM/ViewModelPtr.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "Sections/MovieSceneKeyExemptionsSection.h"
#include "Sequencer.h"
#include "SequencerSelectedKey.h"
#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimeline/ToolableTimelineUtils.h"
#include "ToolableTimeline/ToolableTimeSliderController.h"

namespace UE::Sequencer::ToolableTimeline
{

/** Key range cache for multiple channels */
template <typename TKeyCacheType>
class FMultiChannelKeyCache : public TSharedFromThis<FMultiChannelKeyCache<TKeyCacheType>>
{
public:
	explicit FMultiChannelKeyCache() = delete;

	/** Constructor to cache all keys in a specific tick frame range */
	explicit FMultiChannelKeyCache(const TSharedRef<FToolableTimeline>& InTimeline
		, const TRange<FFrameNumber>& InFrameRange = TRange<FFrameNumber>::All())
	{
		for (const TWeakViewModelPtr<FChannelModel>& WeakChannelModel : InTimeline->GetChannelModels())
		{
			const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
			if (!ChannelModel.IsValid()/* || !ChannelModel->IsAnimated()*/)
			{
				continue;
			}

			FChannelKeyRangeCache<TKeyCacheType>& NewChannelCache = ChannelCache.Emplace_GetRef(ChannelModel, InFrameRange);
			if (NewChannelCache.KeyCache.IsEmpty())
			{
				ChannelCache.Pop(EAllowShrinking::No);
			}
		}
	}

	/** Constructor to cache all keys in a specific tick frame range */
	explicit FMultiChannelKeyCache(const TSet<FSequencerSelectedKey>& InKeys)
	{
		TMap<TWeakViewModelPtr<FChannelModel>, TArray<FKeyHandle>> KeyHandlesByChannel;

		for (const FSequencerSelectedKey& SelectedKey : InKeys)
		{
			if (const TViewModelPtr<FChannelModel> ChannelModel = SelectedKey.WeakChannel.Pin())
			{
				KeyHandlesByChannel.FindOrAdd(ChannelModel).Add(SelectedKey.KeyHandle);
			}
		}

		for (const TPair<TWeakViewModelPtr<FChannelModel>, TArray<FKeyHandle>>& Pair : KeyHandlesByChannel)
		{
			const TViewModelPtr<FChannelModel> ChannelModel = Pair.Key.Pin();
			if (!ChannelModel.IsValid())
			{
				continue;
			}

			FChannelKeyRangeCache<TKeyCacheType>& NewChannelCache = ChannelCache.Emplace_GetRef(ChannelModel, Pair.Value);
			if (NewChannelCache.KeyCache.IsEmpty())
			{
				ChannelCache.Pop(EAllowShrinking::No);
			}
		}
	}

	virtual ~FMultiChannelKeyCache()
	{
		Reset();
	}

	void Reset()
	{
		ChannelCache.Reset();
		InitialSectionRanges.Reset();

		WeakModifiedObjectsThisDrag.Reset();

		bSnapExemptionsCached = false;

		// This cache's hints only describe the drag it is caching, so they go when it does.
		// FMoveKeysAndSections discards its own hints in its destructor for the same reason.
		KeyEditHintRecord.DiscardPublished();
	}

	/** Restores the section bounds captured at drag start, undoing any mid-drag ExpandToFrame growth.
	 * @return True if any section range was rewound */
	bool RestoreInitialSectionRanges()
	{
		bool bAnyRewound = false;

		for (const TPair<TWeakObjectPtr<UMovieSceneSection>, TRange<FFrameNumber>>& Pair : InitialSectionRanges)
		{
			UMovieSceneSection* const Section = Pair.Key.Get();
			if (!Section)
			{
				continue;
			}

			const TRange<FFrameNumber> ExpandedRange = Section->GetRange();
			Section->SetRange(Pair.Value);

			// SetRange refuses read-only and unmodifiable sections, and the engine fixup bails on the
			// same condition, so a refused rewind must not offset the channels either
			if (Section->GetRange() == ExpandedRange)
			{
				continue;
			}

			bAnyRewound = true;

			// ExpandToFrame paired the start growth with FixupRelativeKeyframes, which SetRange does not
			// invert. That fixup is protected, so mirror it here to shift the relative channels back,
			// using the same inclusive-frame math the engine used.
			if (!ExpandedRange.GetLowerBound().IsOpen() && !Pair.Value.GetLowerBound().IsOpen())
			{
				const FFrameNumber StartOffset = UE::MovieScene::DiscreteInclusiveLower(Pair.Value) - UE::MovieScene::DiscreteInclusiveLower(ExpandedRange);
				if (StartOffset != 0)
				{
					OffsetRelativeChannels(*Section, StartOffset);
				}
			}
		}

		return bAnyRewound;
	}

	/** Mirrors the protected UMovieSceneSection::FixupRelativeKeyframes for the restore path */
	static void OffsetRelativeChannels(UMovieSceneSection& InSection, const FFrameNumber InStartOffset)
	{
		for (const FMovieSceneChannelEntry& Entry : InSection.GetChannelProxy().GetAllEntries())
		{
			const TArrayView<FMovieSceneChannel* const> Channels = Entry.GetChannels();
			const TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry.GetMetaData();
			for (int32 Index = 0; Index < Channels.Num(); ++Index)
			{
				if (MetaData[Index].bRelativeToSection)
				{
					UObject* const OwningObject = MetaData[Index].WeakOwningObject.Get();
					if (OwningObject && OwningObject != &InSection)
					{
						OwningObject->Modify();
					}

					Channels[Index]->Offset(-InStartOffset);
				}
			}
		}
	}

	bool IsEmpty() const
	{
		return ChannelCache.IsEmpty();
	}

	int32 Num() const
	{
		return ChannelCache.Num();
	}

	/** @return All channel key handles that are a part of this cache */
	TSet<FKeyHandle> GetAllKeyHandles() const
	{
		TSet<FKeyHandle> OutKeyHandles;

		for (const FChannelKeyRangeCache<TKeyCacheType>& Cache : ChannelCache)
		{
			for (const TKeyCacheType& KeyCache : Cache.KeyCache)
			{
				OutKeyHandles.Add(KeyCache.Handle);
			}
		}

		return OutKeyHandles;
	}

	/** Applies a function to each channel key range cache.
	 * Return true in the function to continue processing. Return false to stop processing early. */
	void ForEachChannelCache(TFunctionRef<bool(FChannelKeyRangeCache<TKeyCacheType>&
		, const TViewModelPtr<FChannelModel>&)> InFunction)
	{
		for (int32 ChannelIndex = 0; ChannelIndex < ChannelCache.Num(); ChannelIndex++)
		{
			FChannelKeyRangeCache<TKeyCacheType>& Cache = ChannelCache[ChannelIndex];
			const TViewModelPtr<FChannelModel> ChannelModel = Cache.WeakChannelModel.Pin();
			if (!ChannelModel.IsValid())
			{
				continue;
			}

			if (!InFunction(Cache, ChannelModel))
			{
				break;
			}
		}
	}

	void ForEachChannelKey(TFunctionRef<bool(FChannelKeyRangeCache<TKeyCacheType>&
		, const TViewModelPtr<FChannelModel>&, const int32, TKeyCacheType&)> InFunction)
	{
		for (int32 ChannelIndex = 0; ChannelIndex < ChannelCache.Num(); ChannelIndex++)
		{
			bool bContinue = true;

			ForEachChannelKey(ChannelIndex, [&InFunction, &bContinue](FChannelKeyRangeCache<TKeyCacheType>& InCache
				, const TViewModelPtr<FChannelModel>& InChannelModel
				, const int32 InKeyIndex
				, TKeyCacheType& InKeyCache)
			{
				if (!InFunction(InCache, InChannelModel, InKeyIndex, InKeyCache))
				{
					bContinue = false;
					return false;
				}
				return true;
			});
			
			if (!bContinue)
			{
				return;
			}
		}
	}

	void ForEachChannelKey(const int32 InChannelIndex
		, TFunctionRef<bool(FChannelKeyRangeCache<TKeyCacheType>&
			, const TViewModelPtr<FChannelModel>&, const int32, TKeyCacheType&)> InFunction)
	{
		if (ensure(ChannelCache.IsValidIndex(InChannelIndex)))
		{
			ChannelCache[InChannelIndex].ForEachKey(InFunction);
		}
	}

	void RecomputeForDrag(const TSharedRef<FToolableTimeline>& InTimeline
		, const FFrameTime& InDeltaTickTime
		, const bool bInSnapKeys = true)
	{
		const TSharedRef<FToolableTimeSliderController> TimeSliderController = InTimeline->GetTimeSliderController();
		const FFrameRate TickResolution = TimeSliderController->GetTickResolution();
		const FFrameRate DisplayRate = TimeSliderController->GetDisplayRate();

		const bool bSnapEnabled = bInSnapKeys && TimeSliderController->IsSnapEnabled();
		const int32 ChannelCount = ChannelCache.Num();

		// Resolve snap exemptions once on the game thread (they read live section data) so the parallel recompute
		// only reads the cached per-key flag. Skip while snapping is off; a later tick resolves if it toggles on.
		if (bSnapEnabled && !bSnapExemptionsCached)
		{
			CacheSnapExemptions();
			bSnapExemptionsCached = true;
		}

		// Compute the new key times
		// ParallelFor has overhead; don't pay it for tiny workloads
		if (ChannelCount >= ParallelThreshold)
		{
			TArray<FChannelKeyRangeCache<TKeyCacheType>>& ChannelCacheRef = ChannelCache;

			ParallelFor(ChannelCount, [&ChannelCacheRef, &TickResolution, &DisplayRate, InDeltaTickTime, bSnapEnabled]
				(const int32 InChannelIndex)
				{
					if (ensure(ChannelCacheRef.IsValidIndex(InChannelIndex)))
					{
						RecomputeLastDraggedFrameTimesFromDrag(ChannelCacheRef[InChannelIndex]
							, TickResolution, DisplayRate, InDeltaTickTime, bSnapEnabled);
					}
				});
		}
		else
		{
			for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
			{
				RecomputeLastDraggedFrameTimesFromDrag(ChannelCache[ChannelIndex]
					, TickResolution, DisplayRate, InDeltaTickTime, bSnapEnabled);
			}
		}
	}

	void RestoreInitialFrameTimes()
	{
		const int32 ChannelCount = ChannelCache.Num();

		if (ChannelCount >= ParallelThreshold)
		{
			TArray<FChannelKeyRangeCache<TKeyCacheType>>& ChannelCacheRef = ChannelCache;

			ParallelFor(ChannelCount, [&ChannelCacheRef](const int32 InChannelIndex)
			{
				if (!ensure(ChannelCacheRef.IsValidIndex(InChannelIndex)))
				{
					return;
				}

				FChannelKeyRangeCache<TKeyCacheType>& Cache = ChannelCacheRef[InChannelIndex];
				for (TKeyCacheType& KeyCache : Cache.KeyCache)
				{
					KeyCache.LastDraggedFrameTime = KeyCache.InitialFrameTime;
				}
			});
		}
		else
		{
			for (FChannelKeyRangeCache<TKeyCacheType>& Cache : ChannelCache)
			{
				for (TKeyCacheType& KeyCache : Cache.KeyCache)
				{
					KeyCache.LastDraggedFrameTime = KeyCache.InitialFrameTime;
				}
			}
		}
	}

	/** @return True if any channel applied a change */
	bool ApplyKeyTimes(const TSharedRef<FToolableTimeline>& InTimeline, const bool bInNotifyMovieSceneDataChanged = true)
	{
		TArray<FPreparedChannelApply> PreparedChannels;
		PrepareKeyTimeChanges(InTimeline, PreparedChannels);

		// Defer the change broadcasts until the hints are committed. A listener that writes a
		// companion channel then bumps the signature past the hint's post-edit signature, so its
		// write can never be folded into the hint's window. Relies on the drag transaction's
		// outer defer scope; a caller without one would flush the handler and signal
		// FTrackModel::ForceUpdate on every tick.
		const UE::MovieScene::FScopedSignedObjectModifyDefer DeferBroadcasts;

		bool bAnyChanged = false;
		KeyEditHintRecord.Reset();
		FirstMarkedSignedObjectsThisTick.Reset();

		// Commit switch channels first. A switch key's SetKeyTimes synchronously fires the boundary tracker, which
		// reconciles its companion pair in place only while the destination is still empty.
		for (FPreparedChannelApply& Prepared : PreparedChannels)
		{
			Prepared.bIsSwitchChannel = IsSwitchChannelApply(Prepared);
			if (Prepared.bIsSwitchChannel)
			{
				bAnyChanged |= ApplyPreparedChannel(Prepared);
			}
		}

		// Only switch channels have applied so far, so any change up to here is a switch write
		const bool bAnySwitchChannelApplied = bAnyChanged;

		for (FPreparedChannelApply& Prepared : PreparedChannels)
		{
			if (!Prepared.bIsSwitchChannel)
			{
				bAnyChanged |= ApplyPreparedChannel(Prepared);
			}
		}

		if (bAnyChanged)
		{
			// Capture every marked section this tick never wrote, before MarkAsChanged regenerates
			// its signature. Skipped on switch ticks, whose hints are discarded below.
			if (!bAnySwitchChannelApplied)
			{
				for (const TWeakObjectPtr<>& WeakObject : WeakModifiedObjectsThisDrag)
				{
					UObject* const Object = WeakObject.Get();
					if (!Object)
					{
						continue;
					}

					// A channel's owning object can be a sub-object outered to its section, whose
					// MarkAsChanged regenerates the section's signature through the outer walk
					UMovieSceneSection* Section = Cast<UMovieSceneSection>(Object);
					if (!Section)
					{
						Section = Object->GetTypedOuter<UMovieSceneSection>();
					}

					if (Section)
					{
						KeyEditHintRecord.CaptureSection(*Section);
					}
				}
			}

			for (const TWeakObjectPtr<>& WeakObject : WeakModifiedObjectsThisDrag)
			{
				if (UMovieSceneSignedObject* const SignedObject = Cast<UMovieSceneSignedObject>(WeakObject.Get()))
				{
					SignedObject->MarkAsChanged();
				}
			}

			// A switch key's SetKeyTimes makes the boundary tracker rewrite companion channels
			// this apply never names, so a tick that wrote a switch channel records no hints
			if (bAnySwitchChannelApplied)
			{
				KeyEditHintRecord.Abort();
			}
			else
			{
				// A hint names every channel one edit wrote, so a channel that cannot be recorded
				// would leave behind a hint that wrongly excludes it. Record all or none.
				for (const FPreparedChannelApply& Prepared : PreparedChannels)
				{
					if (!Prepared.bApplied)
					{
						continue;
					}

					if (!KeyEditHintRecord.AddChannelEdit(Prepared.Section.Get(), Prepared.KeyArea->ResolveChannel()))
					{
						break;
					}
				}
			}

			KeyEditHintRecord.Commit();

			// Broadcast the first-touch notifications now that the hints are committed, keeping
			// the pre-hint cadence of once per object per drag. Later marks flush when the
			// drag's transaction ends.
			for (UMovieSceneSignedObject* const SignedObject : FirstMarkedSignedObjectsThisTick)
			{
				SignedObject->BroadcastChanged();
			}
			FirstMarkedSignedObjectsThisTick.Reset();

			if (const TSharedPtr<ISequencer> Sequencer = InTimeline->GetSequencer())
			{
				if (bInNotifyMovieSceneDataChanged)
				{
					Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
				}
				else
				{
					InTimeline->GetTimeSliderController()->InvalidateKeyRendererKeyData();
					Sequencer->RequestEvaluate();
				}
			}
		}

		return bAnyChanged;
	}

	TArray<FChannelKeyRangeCache<TKeyCacheType>> ChannelCache;

protected:
	/** Section bounds at drag start, keyed by section, used by RestoreInitialSectionRanges */
	TMap<TWeakObjectPtr<UMovieSceneSection>, TRange<FFrameNumber>> InitialSectionRanges;

	struct FPreparedKeyTimeChange
	{
		FKeyHandle Handle;
		FFrameTime NewTime;
		FFrameNumber RequestedFrame;
		TKeyCacheType* KeyCache = nullptr;
	};

	struct FPreparedChannelApply
	{
		int32 ChannelIndex = INDEX_NONE;

		TSharedPtr<IKeyArea> KeyArea;
		TWeakObjectPtr<UMovieSceneSection> Section;
		TWeakObjectPtr<UObject> OwningObject;

		TArray<FPreparedKeyTimeChange> KeyChanges;
		TArray<FKeyHandle> KeyHandles;
		TArray<FFrameNumber> RequestedFrames;
		TArray<FFrameNumber> AppliedFrames;

		FChannelCacheSectionMinMax Extents;
		bool bAnyChanged = false;

		/** Set on the game thread in ApplyKeyTimes, which commits switch channels before their companions */
		bool bIsSwitchChannel = false;

		/** Set once ApplyPreparedChannel writes this channel's key times back to its section */
		bool bApplied = false;
	};

	/**
	 * Recompute frame numbers for keys during a drag operation.
	 * Called from ParallelFor and must be thread-safe. Reads from PreDragCurveData (immutable during drag)
	 * and writes only to the channel at InChannelIndex, ensuring no race conditions between parallel iterations.
	 */
	static void RecomputeLastDraggedFrameTimesFromDrag(FChannelKeyRangeCache<TKeyCacheType>& InChannelCache
		, const FFrameRate& InTickResolution
		, const FFrameRate& InDisplayRate
		, const FFrameTime& InDeltaTickTime
		, const bool bInSnapToFrame)
	{
		InChannelCache.ForEachKey([&InTickResolution, &InDisplayRate, bInSnapToFrame, &InDeltaTickTime]
			(FChannelKeyRangeCache<TKeyCacheType>& InKeyRangeCache
				, const TViewModelPtr<FChannelModel>& InChannelModel
				, const int32 InKeyIndex
				, TKeyCacheType& InKeyCache)
			{
				InKeyCache.LastDraggedFrameTime = bInSnapToFrame
					? Utils::SnapTranslatedKeyTime(InKeyCache, InDeltaTickTime, InTickResolution, InDisplayRate)
					: InKeyCache.InitialFrameTime + InDeltaTickTime;

				return true;
			});
	}

	void PrepareKeyTimeChanges(const TSharedRef<FToolableTimeline>& InTimeline
		, TArray<FPreparedChannelApply>& OutPreparedChannels)
	{
		const int32 ChannelCount = ChannelCache.Num();

		OutPreparedChannels.Reset();
		OutPreparedChannels.SetNum(ChannelCount);

		auto PrepareSingleChannel = [this, &OutPreparedChannels](const int32 InChannelIndex)
		{
			if (!ensure(ChannelCache.IsValidIndex(InChannelIndex)))
			{
				return;
			}

			FChannelKeyRangeCache<TKeyCacheType>& InChannelCache = ChannelCache[InChannelIndex];

			const TViewModelPtr<FChannelModel> InChannelModel = InChannelCache.WeakChannelModel.Pin();
			if (!InChannelModel.IsValid())
			{
				return;
			}

			const TSharedPtr<IKeyArea> KeyArea = InChannelModel->GetKeyArea();
			if (!KeyArea.IsValid())
			{
				return;
			}

			UMovieSceneSection* const Section = InChannelModel->GetSection();
			if (!Section || Section->IsReadOnly())
			{
				return;
			}

			UObject* const OwningObject = InChannelModel->GetOwningObject();

			FPreparedChannelApply Prepared;
			Prepared.ChannelIndex = InChannelIndex;
			Prepared.KeyArea = KeyArea;
			Prepared.Section = Section;
			Prepared.OwningObject = OwningObject;
			Prepared.KeyChanges.Reserve(InChannelCache.KeyCache.Num());
			Prepared.KeyHandles.Reserve(InChannelCache.KeyCache.Num());
			Prepared.RequestedFrames.Reserve(InChannelCache.KeyCache.Num());

			for (TKeyCacheType& InKeyCache : InChannelCache.KeyCache)
			{
				// IMPORTANT:
				// RecomputeForDrag() already produced LastDraggedFrameTime.
				// Do not resnap here.
				const FFrameTime NewKeyTime = InKeyCache.LastDraggedFrameTime;

				// Skip if this key would apply to the same rounded frame as last time.
				if (AreFrameTimesEquivalentForApply(InKeyCache.LastAppliedFrameTime, NewKeyTime))
				{
					continue;
				}

				FPreparedKeyTimeChange& NewChange = Prepared.KeyChanges.AddDefaulted_GetRef();
				NewChange.Handle = InKeyCache.Handle;
				NewChange.NewTime = NewKeyTime;
				NewChange.RequestedFrame = NewKeyTime.RoundToFrame();
				NewChange.KeyCache = &InKeyCache;

				Prepared.KeyHandles.Add(NewChange.Handle);
				Prepared.RequestedFrames.Add(NewChange.RequestedFrame);

				if (!Prepared.Extents.bInitialized)
				{
					Prepared.Extents.Min = NewKeyTime;
					Prepared.Extents.Max = NewKeyTime;
					Prepared.Extents.bInitialized = true;
				}
				else
				{
					Prepared.Extents.Min = FMath::Min(Prepared.Extents.Min, NewKeyTime);
					Prepared.Extents.Max = FMath::Max(Prepared.Extents.Max, NewKeyTime);
				}

				Prepared.bAnyChanged = true;
			}

			OutPreparedChannels[InChannelIndex] = MoveTemp(Prepared);
		};

		if (ChannelCount >= ParallelThreshold)
		{
			ParallelFor(ChannelCount, [&PrepareSingleChannel](const int32 InChannelIndex)
			{
				PrepareSingleChannel(InChannelIndex);
			});
		}
		else
		{
			for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
			{
				PrepareSingleChannel(ChannelIndex);
			}
		}
	}

	static bool AreFrameTimesEquivalentForApply(const FFrameTime& InA, const FFrameTime& InB)
	{
		return InA.RoundToFrame() == InB.RoundToFrame();
	}

	void MarkOwningObjectModifiedOnce(UObject* const InOwningObject)
	{
		if (!InOwningObject || WeakModifiedObjectsThisDrag.Contains(InOwningObject))
		{
			return;
		}

		InOwningObject->SetFlags(RF_Transactional);
		InOwningObject->Modify();

		if (UMovieSceneSignedObject* const SignedObject = Cast<UMovieSceneSignedObject>(InOwningObject))
		{
			SignedObject->MarkAsChanged();
			FirstMarkedSignedObjectsThisTick.Add(SignedObject);
		}

		WeakModifiedObjectsThisDrag.Add(InOwningObject);
	}

	/** @return True if the prepared channel is a switch channel, whose keys commit before their companions */
	static bool IsSwitchChannelApply(const FPreparedChannelApply& InPrepared)
	{
		if (!InPrepared.KeyArea.IsValid())
		{
			return false;
		}

		return Utils::IsSwitchChannel(InPrepared.Section.Get(), InPrepared.KeyArea->GetChannel().Get());
	}

	/** Writes one prepared channel's key times back to its section. @return True if anything was written. */
	bool ApplyPreparedChannel(FPreparedChannelApply& InPrepared)
	{
		if (!InPrepared.bAnyChanged || !InPrepared.KeyArea.IsValid())
		{
			return false;
		}

		UObject* const OwningObject = InPrepared.OwningObject.Get();
		UMovieSceneSection* const Section = InPrepared.Section.Get();
		if (!Section || Section->IsReadOnly())
		{
			return false;
		}

		// Capture the signature before the marking and expansion below can regenerate it
		KeyEditHintRecord.CaptureSection(*Section);

		MarkOwningObjectModifiedOnce(OwningObject);

		if (InPrepared.Extents.bInitialized)
		{
			// ExpandToFrame pairs any start change with FixupRelativeKeyframes, so reported times
			// hold and the channels this tick did not write stay correctly hinted as unchanged
			const TRange<FFrameNumber> SectionRange = Section->GetRange();
			const FFrameNumber MinFrame = InPrepared.Extents.Min.FloorToFrame();
			const FFrameNumber MaxFrame = InPrepared.Extents.Max.CeilToFrame();
			const bool bExpandToMin = !SectionRange.Contains(MinFrame);
			const bool bExpandToMax = !SectionRange.Contains(MaxFrame);

			// First growth wins, so an abort rewinds to the bounds this drag actually started from
			if (bExpandToMin || bExpandToMax)
			{
				InitialSectionRanges.FindOrAdd(Section, SectionRange);
			}

			if (bExpandToMin)
			{
				Section->ExpandToFrame(MinFrame);
			}
			if (bExpandToMax)
			{
				Section->ExpandToFrame(MaxFrame);
			}
		}

		InPrepared.AppliedFrames.SetNumUninitialized(InPrepared.KeyHandles.Num());
		InPrepared.KeyArea->SetKeyTimes(InPrepared.KeyHandles, InPrepared.RequestedFrames);
		InPrepared.KeyArea->GetKeyTimes(InPrepared.KeyHandles, InPrepared.AppliedFrames);

		for (int32 KeyIndex = 0; KeyIndex < InPrepared.KeyChanges.Num(); ++KeyIndex)
		{
			FPreparedKeyTimeChange& KeyChange = InPrepared.KeyChanges[KeyIndex];
			if (ensure(KeyChange.KeyCache) && ensure(InPrepared.AppliedFrames.IsValidIndex(KeyIndex)))
			{
				// Record where the write actually landed rather than the requested frame, so a clamped write cannot
				// skip later ticks. A pre-relocate companion frame is harmless because recompute works from
				// InitialFrameTime.
				KeyChange.KeyCache->LastAppliedFrameTime = FFrameTime(InPrepared.AppliedFrames[KeyIndex]);
			}
		}

		InPrepared.bApplied = true;

		return true;
	}

	/** Save which sections have been Modified() during this drag so we don't spam transactions */
	TSet<TWeakObjectPtr<>> WeakModifiedObjectsThisDrag;

	/** Per-tick hint record, a member so its storage is reused across drag ticks */
	FInteractiveKeyEditHintRecord KeyEditHintRecord;

	/** Signed objects first marked this tick, broadcast together once the hints are committed */
	TArray<UMovieSceneSignedObject*> FirstMarkedSignedObjectsThisTick;

private:
	/** Flags the sub-frame boundary companion keys so the drag recompute leaves their exact offset intact. Runs
	 * once per drag on the game thread because it reads live section data. */
	void CacheSnapExemptions()
	{
		ForEachChannelCache([]
			(FChannelKeyRangeCache<TKeyCacheType>& InChannelCache
				, const TViewModelPtr<FChannelModel>& InChannelModel)
			{
				InChannelCache.CacheSnapExemptions();

				return true;
			});
	}

	/** Set once CacheSnapExemptions has run this drag. Reset clears it for any path that reuses the cache. */
	bool bSnapExemptionsCached = false;

	static constexpr int32 ParallelThreshold = 16;
};

} // namespace UE::Sequencer::ToolableTimeline
