// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FilterAreaManager.h"

#include "Sequencer.h"
#include "Filters/Linking/Mode/LinkedFilterViewModel.h"

namespace UE::Sequencer
{
FFilterAreaManager::FFilterAreaManager(
	FName InFilterAreaConfigId,
	const TWeakPtr<FSequencer>& InWeakSequencer, 
	const TSharedRef<FLinkedFilterViewModel>& InFilterModel
	)
	: FilterModel(InFilterModel)
	, CommandBinder(InFilterAreaConfigId, InWeakSequencer, FilterModel)
	, FilterModeConfigManager(InFilterAreaConfigId, InWeakSequencer, FilterModel)
	, LinkedToUnlinkedCopier(FilterModel, InFilterAreaConfigId, InWeakSequencer)
{
	FilterModel->GetInstancedFilterBar()->RequestFilterUpdate();
}
}
