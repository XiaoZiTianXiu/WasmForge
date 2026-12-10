// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/UICommandList.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ControlRigEditor
{
class FActorPickingViewModel;
class FBakeConstraintsViewModel;
class FConstraintCreationViewModel;
class FConstraintsAutoModeViewModel;
class FConstraintsVisualizationInteropViewModel;
struct FConstraintsViewModels;

/** Binds the constraints editor commands to the relevant view models. */
class FConstraintsCommandBinder : public FNoncopyable
{
public:

	explicit FConstraintsCommandBinder(const FConstraintsViewModels& InViewModels);

	const TSharedRef<FUICommandList>& GetCommandList() const { return CommandList; }

private:

	/** Drives the constraint creation form; target of the swap and create commands. */
	const TSharedRef<FConstraintCreationViewModel> CreationViewModel;
	/** Owns the selection auto mode; target of the auto mode commands. */
	const TSharedRef<FConstraintsAutoModeViewModel> AutoModeViewModel;
	/** Fills the child / parent from the selection; target of the pick commands. */
	const TSharedRef<FActorPickingViewModel> ActorPickingViewModel;
	/** Enables / disables the in-viewport visualization; target of the visualization toggle command. */
	const TSharedRef<FConstraintsVisualizationInteropViewModel> VisualizationInteropViewModel;
	/** Holds the constraints to bake (fed by the list selection); target of the quick bake command. */
	const TSharedRef<FBakeConstraintsViewModel> BakeViewModel;

	/** Holds our command bindings. */
	const TSharedRef<FUICommandList> CommandList;
};
}
