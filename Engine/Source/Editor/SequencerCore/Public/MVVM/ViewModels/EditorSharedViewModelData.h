// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MVVM/SharedViewModelData.h"
#include "MVVM/ViewModels/EditorViewModel.h"

#define UE_API SEQUENCERCORE_API

namespace UE::Sequencer
{

class FEditorSharedViewModelData
	: public FSharedViewModelData
{
public:

	UE_SEQUENCER_DECLARE_CASTABLE_API(UE_API, FEditorSharedViewModelData, FSharedViewModelData);

	FEditorSharedViewModelData(TSharedRef<FEditorViewModel> InEditor)
		: WeakEditor(InEditor)
	{
	}

	TSharedPtr<FEditorViewModel> GetEditor() const
	{
		return WeakEditor.Pin();
	}

private:

	/** The editor view model for this shared data */
	TWeakPtr<FEditorViewModel> WeakEditor;
};

} // namespace UE::Sequencer

#undef UE_API
