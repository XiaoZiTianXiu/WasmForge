// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "MVVM/ViewModelPtr.h"
#include "ToolableTimelineChannelCache.generated.h"

class ISequencer;

UENUM()
enum class ETimelineKeyDisplay : uint8
{
	/** Show keys for selected and pinned objects on the timeline */
	SelectedAndPinned,
	/** Show keys for selected objects on the timeline */
	Selected,
	/** Show all keys for all objects on the timeline */
	All
};

namespace UE::Sequencer
{
	class FChannelModel;
}

namespace UE::Sequencer::ToolableTimeline
{

class FToolableTimeline;

class FToolableTimelineChannelCache
{
public:
	FToolableTimelineChannelCache(const FToolableTimeline& InTimeline);

	/** Adopts an already refiltered result and the gather it came from, skipping both the walk and the filter pass */
	FToolableTimelineChannelCache(TSet<TWeakViewModelPtr<FChannelModel>>&& InWeakChannelModels
		, TSet<TWeakViewModelPtr<FChannelModel>>&& InPreFilterWeakChannelModels);

	const TSet<TWeakViewModelPtr<FChannelModel>>& GetChannelModels() const;

	/** The gathered channel models before the registered channel filters ran, the gather itself when they did not run */
	const TSet<TWeakViewModelPtr<FChannelModel>>& GetPreFilterChannelModels() const;

	/**
	 * Avoids regathering the view model tree by refiltering the stored unfiltered gather.
	 * A true return with an unset OutRefilteredChannelModels means the caller has to fall back to a full recache.
	 */
	bool ShouldRecacheForExtendedFilters(const FToolableTimeline& InTimeline
		, TOptional<TSet<TWeakViewModelPtr<FChannelModel>>>& OutRefilteredChannelModels) const;

	/** Hands the unfiltered gather to a replacement cache built from a refiltered result */
	TSet<TWeakViewModelPtr<FChannelModel>> TakePreFilterChannelModels();

private:
	void ApplyExtendedFilters(const FToolableTimeline& InTimeline);

	void GatherChannelsFromAdditionalSelectedViewModels(const ISequencer& InSequencer
		, TSet<TWeakViewModelPtr<FChannelModel>>& OutWeakChannelModels);

	/** Cached channel models being processed by the timeline */
	TSet<TWeakViewModelPtr<FChannelModel>> WeakChannelModels;

	/** Lets filter results be revalidated without regathering the view model tree */
	TSet<TWeakViewModelPtr<FChannelModel>> PreFilterWeakChannelModels;
};

} // namespace UE::Sequencer::ToolableTimeline
