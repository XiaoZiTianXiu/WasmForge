// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSelectionUtils.h"

#include "AnimDetails/AnimDetailsProxyManager.h"
#include "AnimDetails/AnimDetailsSelection.h"
#include "ControlRig.h"
#include "CoreTypes.h"
#include "EditMode/ControlRigEditMode.h"
#include "IKeyArea.h"
#include "ISequencer.h"
#include "Internationalization/Text.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/CategoryModel.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/TrackModel.h"
#include "MVVM/ViewModels/ViewModelIterators.h"
#include "Misc/AssertionMacros.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"

namespace UE::ControlRig
{
bool IsAnimDetailsChangingSelection(FControlRigEditMode& InControlMode)
{
	UAnimDetailsProxyManager* DetailsProxyManager = InControlMode.GetAnimDetailsProxyManager();
	
	UAnimDetailsSelection* DetailsSelection = DetailsProxyManager ? DetailsProxyManager->GetAnimDetailsSelection() : nullptr;
	const bool bIsDetailsChangingSelection = DetailsSelection && DetailsSelection->IsAnimLayersChangingSelection();
	
	return bIsDetailsChangingSelection;
}

namespace SelectionDetail
{
/** Number of FScopedControlSelectionChange currently in scope. */
static int32 NumControlSelectionChangeScopes = 0;

class FControlSelectionCache
{
	/** Value: Caches result of UControlRig::CurrentControlSelection. */
	TMap<const UControlRig*, TArray<FName>> RigToSelectedControlNames;
	
public:
	
	/** @return Names of the controls selected in the given control rig. */
	const TArray<FName>& FindOrAdd(const UControlRig& InControlRig)
	{
		const TArray<FName>* SelectedControls = RigToSelectedControlNames.Find(&InControlRig);
		if (SelectedControls)
		{
			return *SelectedControls;
		}
		
		TArray<FName>& ControlNames = RigToSelectedControlNames.Add(&InControlRig);
		for (const FName ControlName : InControlRig.CurrentControlSelection())
		{
			ControlNames.AddUnique(ControlName);
		}
		return ControlNames;
	}
};
}

FScopedControlSelectionChange::FScopedControlSelectionChange()
{
	++SelectionDetail::NumControlSelectionChangeScopes;
}

FScopedControlSelectionChange::~FScopedControlSelectionChange()
{
	const int32 NewCount = --SelectionDetail::NumControlSelectionChangeScopes;
	ensureMsgf(NewCount >= 0, TEXT("RAII mismatch between scoped control selection changes! Count reached %d"), NewCount);
}

bool IsChangingControlSelection()
{
	return SelectionDetail::NumControlSelectionChangeScopes > 0;
}

void EnumerateOutlinerExtensionsForCurrentControlSelection(
	const ISequencer& InSequencer, TFunctionRef<bool(const Sequencer::TViewModelPtr<Sequencer::IOutlinerExtension>&)> InCallback
	)
{
	using namespace UE::Sequencer;

	const TSharedPtr<FSequencerEditorViewModel> ViewModel = InSequencer.GetViewModel();
	const TViewModelPtr<FViewModel> RootModel = ViewModel ? ViewModel->GetRootModel() : nullptr;
	if (!RootModel)
	{
		return;
	}

	SelectionDetail::FControlSelectionCache RigToSelectedControlNames;
	for (const TViewModelPtr<FChannelGroupOutlinerModel>& ChannelModel : RootModel->GetDescendantsOfType<FChannelGroupOutlinerModel>())
	{
		for (const TSharedRef<IKeyArea>& KeyArea : ChannelModel->GetAllKeyAreas())
		{
			const UMovieSceneControlRigParameterSection* const ControlRigSection = Cast<UMovieSceneControlRigParameterSection>(KeyArea->GetOwningSection());
			if (!ControlRigSection || !ControlRigSection->GetControlRig())
			{
				continue;
			}
			
			const UControlRig* const ControlRig = ControlRigSection->GetControlRig();
			const MovieScene::FControlRigChannelMetaData ChannelMetaData = ControlRigSection->GetChannelMetaData(KeyArea->GetChannel().Get());
			if (!ChannelMetaData)
			{
				continue;
			}

			const TArray<FName>& SelectedControls = RigToSelectedControlNames.FindOrAdd(*ControlRig);
			if (SelectedControls.Contains(ChannelMetaData.GetControlName()) && !InCallback(ChannelModel))
			{
				return;
			}
		}
	}
}
} // namespace UE::ControlRig