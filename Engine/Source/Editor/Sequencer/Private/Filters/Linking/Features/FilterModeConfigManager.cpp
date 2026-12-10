// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FilterModeConfigManager.h"

#include "Sequencer.h"
#include "Filters/Linking/Mode/ILinkedFilterViewModel.h"

namespace UE::Sequencer
{
namespace ConfigDetail
{
static void ApplyConfig(
	FName InFilterAreaConfigId, const TWeakPtr<FSequencer>& InWeakSequencer, const TSharedRef<ILinkedFilterViewModel>& InLinkedFilterViewModel
	)
{
	const TSharedPtr<FSequencer> Sequencer = InWeakSequencer.Pin();
	USequencerSettings* Settings = Sequencer ? Sequencer->GetSequencerSettings() : nullptr;
	FSequencerFilterAreaConfig* Config = Settings ? Settings->FindTrackFilterArea(InFilterAreaConfigId) : nullptr;
	if (Config)
	{
		InLinkedFilterViewModel->SetFilterMode(Config->IsLinkedFiltering() ? ELinkedFilterMode::Linked : ELinkedFilterMode::Instanced); 
	}
}
}

FFilterModeConfigManager::FFilterModeConfigManager(
	FName InFilterAreaConfigId, TWeakPtr<FSequencer> InWeakSequencer, const TSharedRef<ILinkedFilterViewModel>& InLinkedFilterViewModel
	)
	: FilterAreaConfigId(InFilterAreaConfigId)
	, WeakSequencer(MoveTemp(InWeakSequencer))
	, LinkingModel(InLinkedFilterViewModel)
{
	ConfigDetail::ApplyConfig(FilterAreaConfigId, WeakSequencer, LinkingModel);
	LinkingModel->OnFilterModeChanged().AddRaw(this, &FFilterModeConfigManager::OnFilterModeChanged);
}

FFilterModeConfigManager::~FFilterModeConfigManager()
{
	LinkingModel->OnFilterModeChanged().RemoveAll(this);
}

void FFilterModeConfigManager::OnFilterModeChanged() const
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	USequencerSettings* Settings = Sequencer ? Sequencer->GetSequencerSettings() : nullptr;
	if (!Settings)
	{
		return;
	}
	
	constexpr bool bSaveConfig = false;
	FSequencerFilterAreaConfig& Config = Settings->FindOrAddTrackFilterArea(FilterAreaConfigId, bSaveConfig);
	Config.SetIsLinkedFiltering(LinkingModel->GetFilterMode() == ELinkedFilterMode::Linked);
	Settings->SaveConfig();
}
} // namespace UE::Sequencer
