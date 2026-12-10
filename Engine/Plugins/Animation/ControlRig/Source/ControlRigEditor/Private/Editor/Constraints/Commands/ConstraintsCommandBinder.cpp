// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintsCommandBinder.h"

#include "ControlRigConstraintsCommands.h"
#include "Editor/Constraints/ViewModels/BakeConstraintsViewModel.h"
#include "Editor/Constraints/ViewModels/Creation/ActorPickingViewModel.h"
#include "Editor/Constraints/ViewModels/Creation/ConstraintCreationViewModel.h"
#include "Editor/Constraints/ViewModels/ConstraintsViewModels.h"
#include "Editor/Constraints/ViewModels/Creation/ConstraintsAutoModeViewModel.h"
#include "Editor/Constraints/ViewModels/Visualization/ConstraintsVisualizationInteropViewModel.h"

namespace UE::ControlRigEditor
{
FConstraintsCommandBinder::FConstraintsCommandBinder(const FConstraintsViewModels& InViewModels)
	: CreationViewModel(InViewModels.CreationViewModel)
	, AutoModeViewModel(InViewModels.AutoModeViewModel)
	, ActorPickingViewModel(InViewModels.ActorPickingViewModel)
	, VisualizationInteropViewModel(InViewModels.VisualizationInteropViewModel)
	, BakeViewModel(InViewModels.BakeViewModel)
	, CommandList(MakeShared<FUICommandList>())
{
	const FControlRigConstraintsCommands& Commands = FControlRigConstraintsCommands::Get();
	CommandList->MapAction(Commands.SwapChildrenAndParent,
		FExecuteAction::CreateSP(CreationViewModel, &FConstraintCreationViewModel::SwapChildrenAndParent),
		FCanExecuteAction::CreateSP(CreationViewModel, &FConstraintCreationViewModel::CanSwapChildrenAndParent)
		);
	CommandList->MapAction(Commands.CreateConstraint,
		FExecuteAction::CreateSP(CreationViewModel, &FConstraintCreationViewModel::CreateConstraintFromChildren),
		FCanExecuteAction::CreateSP(CreationViewModel, &FConstraintCreationViewModel::CanCreateConstraintFromChildren)
		);
	CommandList->MapAction(Commands.PickChildrenFromSelection,
		FExecuteAction::CreateSP(ActorPickingViewModel, &FActorPickingViewModel::PickChildrenFromSelection)
		);
	CommandList->MapAction(Commands.PickParentFromSelection,
		FExecuteAction::CreateSP(ActorPickingViewModel, &FActorPickingViewModel::PickParentFromSelection)
		);
	CommandList->MapAction(Commands.Bake,
		FExecuteAction::CreateSP(BakeViewModel, &FBakeConstraintsViewModel::Bake),
		FCanExecuteAction::CreateSP(BakeViewModel, &FBakeConstraintsViewModel::CanBake)
		);

	static_assert(static_cast<int32>(EConstraintSelectionAutoMode::Count) == 2,
		"ToggleCycle assumes exactly None and Cycle; revisit if more modes are added.");
	CommandList->MapAction(Commands.ToggleCycle,
		FExecuteAction::CreateSP(AutoModeViewModel, &FConstraintsAutoModeViewModel::ToggleCycle),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(AutoModeViewModel, &FConstraintsAutoModeViewModel::IsAutoMode, EConstraintSelectionAutoMode::Cycle)
		);
	CommandList->MapAction(Commands.ToggleConstraintsVisualization,
		FExecuteAction::CreateSP(VisualizationInteropViewModel, &FConstraintsVisualizationInteropViewModel::ToggleVisualization),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(VisualizationInteropViewModel, &FConstraintsVisualizationInteropViewModel::IsVisualizationEnabled)
		);
}
}
