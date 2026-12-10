// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IKeyArea.h"
#include "Math/Range.h"
#include "MVVM/Selection/ChannelOwnerIdentity.h"
#include "MVVM/ViewModelPtr.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "Sections/MovieSceneKeyExemptionsSection.h"
#include "Templates/Function.h"
#include "ToolableTimeline/ToolableTimelineUtils.h"

namespace UE::Sequencer::ToolableTimeline
{

/** Cache for a single channel key */
struct FChannelKeyCache
{
	FKeyHandle Handle;

	FFrameTime InitialFrameTime;

	FFrameTime LastDraggedFrameTime;

	FFrameTime LastAppliedFrameTime;

	/** Preserve this key's sub-frame offset instead of snapping it away, so a switch boundary's companion is not rounded
	 * onto its on-frame partner and collapsed. SnapTranslatedKeyTime and SnapRetimedKeyTime each do it a different way.
	 * Resolved once per drag by CacheSnapExemptions. */
	bool bExemptFromSnap = false;
};

/** Frame time span the changed keys cover, used to grow the section range */
struct FChannelCacheSectionMinMax
{
	FFrameTime Min;
	FFrameTime Max;
	bool bInitialized = false;
};

/** Key range cache for a single channel */
template <typename TKeyCacheType>
struct FChannelKeyRangeCache
{
	static_assert(TIsDerivedFrom<TKeyCacheType, FChannelKeyCache>::IsDerived, "TKeyCacheType must derive from FChannelKeyCache");

	explicit FChannelKeyRangeCache() = delete;

	explicit FChannelKeyRangeCache(const TViewModelPtr<FChannelModel>& InChannelModel
		, const TRange<FFrameNumber>& InFrameRange = TRange<FFrameNumber>::All())
		: WeakChannelModel(InChannelModel)
	{
		if (!InChannelModel.IsValid())
		{
			return;
		}

		const TSharedPtr<IKeyArea> KeyArea = InChannelModel->GetKeyArea();
		if (!KeyArea.IsValid())
		{
			return;
		}

		ChannelIdentity = FChannelOwnerIdentity::FromChannel(*InChannelModel);

		// Querying the raw range would also cache the key sitting exactly on an exclusive upper bound
		const TRange<FFrameNumber> KeyQueryRange = Utils::MakeChannelKeyQueryRange(InFrameRange);
		if (KeyQueryRange.IsEmpty())
		{
			return;
		}

		TArray<FKeyHandle> KeyHandles;
		KeyArea->GetKeyHandles(KeyHandles, KeyQueryRange);
		if (KeyHandles.IsEmpty())
		{
			return;
		}

		TArray<FFrameNumber> KeyTimes;
		KeyTimes.SetNumUninitialized(KeyHandles.Num());
		KeyArea->GetKeyTimes(KeyHandles, KeyTimes);

		KeyCache.Reserve(KeyHandles.Num());

		for (int32 KeyIndex = 0; KeyIndex < KeyHandles.Num(); ++KeyIndex)
		{
			TKeyCacheType& CachedKey = KeyCache.AddDefaulted_GetRef();
			CachedKey.Handle = KeyHandles[KeyIndex];
			CachedKey.InitialFrameTime = FFrameTime(KeyTimes[KeyIndex]);
			CachedKey.LastDraggedFrameTime = CachedKey.InitialFrameTime;
			CachedKey.LastAppliedFrameTime = CachedKey.InitialFrameTime;
		}
	}

	explicit FChannelKeyRangeCache(const TViewModelPtr<FChannelModel>& InChannelModel
		, const TArray<FKeyHandle>& InKeyHandles)
		: WeakChannelModel(InChannelModel)
	{
		if (!InChannelModel.IsValid() || InKeyHandles.IsEmpty())
		{
			return;
		}

		const TSharedPtr<IKeyArea> KeyArea = InChannelModel->GetKeyArea();
		if (!KeyArea.IsValid())
		{
			return;
		}

		ChannelIdentity = FChannelOwnerIdentity::FromChannel(*InChannelModel);

		TSet<FKeyHandle> UniqueKeyHandles;
		UniqueKeyHandles.Reserve(InKeyHandles.Num());

		TArray<FKeyHandle> KeyHandleArray;
		KeyHandleArray.Reserve(InKeyHandles.Num());

		for (const FKeyHandle KeyHandle : InKeyHandles)
		{
			if (!UniqueKeyHandles.Contains(KeyHandle))
			{
				UniqueKeyHandles.Add(KeyHandle);
				KeyHandleArray.Add(KeyHandle);
			}
		}

		if (UniqueKeyHandles.IsEmpty())
		{
			return;
		}

		TArray<FFrameNumber> KeyTimes;
		KeyTimes.SetNumUninitialized(UniqueKeyHandles.Num());
		KeyArea->GetKeyTimes(KeyHandleArray, KeyTimes);

		KeyCache.Reserve(UniqueKeyHandles.Num());

		for (int32 KeyIndex = 0; KeyIndex < KeyHandleArray.Num(); ++KeyIndex)
		{
			TKeyCacheType& CachedKey = KeyCache.AddDefaulted_GetRef();
			CachedKey.Handle = KeyHandleArray[KeyIndex];
			CachedKey.InitialFrameTime = FFrameTime(KeyTimes[KeyIndex]);
			CachedKey.LastDraggedFrameTime = CachedKey.InitialFrameTime;
			CachedKey.LastAppliedFrameTime = CachedKey.InitialFrameTime;
		}
	}

	void ForEachKey(TFunctionRef<bool(FChannelKeyRangeCache<TKeyCacheType>&
		, const TViewModelPtr<FChannelModel>&, const int32, TKeyCacheType&)> InFunction)
	{
		const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			return;
		}

		// For each key on the channel, compute new time
		for (int32 KeyIndex = 0; KeyIndex < KeyCache.Num(); ++KeyIndex)
		{
			if (!InFunction(*this, ChannelModel, KeyIndex, KeyCache[KeyIndex]))
			{
				break;
			}
		}
	}

	/** Flags this channel's sub-frame boundary companion keys so the drag recompute leaves their exact offset
	 * intact. Reads live section data, so the caller must run it on the game thread. */
	void CacheSnapExemptions()
	{
		const TViewModelPtr<FChannelModel> ChannelModel = WeakChannelModel.Pin();
		if (!ChannelModel.IsValid())
		{
			return;
		}

		const IMovieSceneKeyExemptionsSection* ExemptSection = nullptr;
		const FMovieSceneChannel* Channel = nullptr;
		if (!Utils::GetKeyExemptionContext(ChannelModel->GetSection(), ChannelModel->GetKeyArea(), ExemptSection, Channel))
		{
			return;
		}

		for (TKeyCacheType& CachedKey : KeyCache)
		{
			CachedKey.bExemptFromSnap = ExemptSection->ShouldPrevent(
				EMovieSceneKeyExemptionOperation::KeySnap, Channel, CachedKey.InitialFrameTime.RoundToFrame());
		}
	}

	/** Channel model of the key handles */
	TWeakViewModelPtr<FChannelModel> WeakChannelModel;

	/** Section and channel name the model was built from, so a replaced model can be found again */
	FChannelOwnerIdentity ChannelIdentity;

	TArray<TKeyCacheType> KeyCache;
};

} // namespace UE::Sequencer::ToolableTimeline
