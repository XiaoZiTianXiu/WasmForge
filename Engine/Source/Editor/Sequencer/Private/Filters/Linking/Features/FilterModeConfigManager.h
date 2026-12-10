// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

class FSequencer;

namespace UE::Sequencer
{
class ILinkedFilterViewModel;

/** Responsible for saving and loading FSequencerFilterAreaConfig::bIsLinkedFiltering. */
class FFilterModeConfigManager : public FNoncopyable
{
public:
	
	explicit FFilterModeConfigManager(
		FName InFilterAreaConfigId, TWeakPtr<FSequencer> InWeakSequencer, const TSharedRef<ILinkedFilterViewModel>& InLinkedFilterViewModel
		);
	~FFilterModeConfigManager();
	
private:
	
	/** @see USequencerSettings::FindOrAddTrackFilterArea. */
	const FName FilterAreaConfigId;
	/** Used to get Sequencer settings. */
	const TWeakPtr<FSequencer> WeakSequencer;
	
	/** Used to listen when the filter mode changes */
	const TSharedRef<ILinkedFilterViewModel> LinkingModel;
	
	/** Saves the filter mode to config. */
	void OnFilterModeChanged() const;
};
} // namespace UE::Sequencer
