// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/GCObject.h"
#include "UObject/WeakObjectPtr.h"

class FControlRigEditMode;
class UControlRig_ConstraintCreationMainOptionsObject;

namespace UE::ControlRigEditor
{
class FActorPickingViewModel;
class FBakeConstraintsViewModel;
class FConstrainableShapeActorRebindModel;
class FConstraintCreationViewModel;
class FConstraintsAutoModeViewModel;
class FConstraintsDetailsViewModel;
class FConstraintsDisplayModeViewModel;
class FConstraintsListViewModel;
class FConstraintsViewportSelectionViewModel;
class FConstraintsVisualizationInteropViewModel;
class FConstraintTargetAutoPickerModel;
class FConstraintVisualizationManager;
class FRigSelectionViewModel;
class FSelectionOrderViewModel;

/** Owns every view model used by the constraints edition UI and wires their dependencies together. Created and held by the root system. */
struct FConstraintsViewModels : public FGCObject
{
	/** The shared options object the creation form edits and the auto-picker fills. */
	TObjectPtr<UControlRig_ConstraintCreationMainOptionsObject> OptionsObject;

	/** The viewport control selection, shared with the rest of the edit mode UI. */
	const TSharedRef<FRigSelectionViewModel> SelectionViewModel;

	/** Tracks the viewport selection order. Declared after SelectionViewModel, which it listens to. */
	const TSharedRef<FSelectionOrderViewModel> SelectionOrderViewModel;
	/** Fills the creation child / parent from the selection; target of the pick commands. */
	const TSharedRef<FActorPickingViewModel> ActorPickingViewModel;

	/** Drives the constraint creation form. */
	const TSharedRef<FConstraintCreationViewModel> CreationViewModel;
	/** Owns the selection auto mode (persisted in the edit mode settings). Declared before the auto-picker, which reads it. */
	const TSharedRef<FConstraintsAutoModeViewModel> AutoModeViewModel;
	/** Auto-fills the creation child / parent from the viewport control selection. */
	const TSharedRef<FConstraintTargetAutoPickerModel> TargetAutoPicker;
	/** Rebinds the child / parent references when control rig shape actors are recreated (e.g. on undo / redo). */
	const TSharedRef<FConstrainableShapeActorRebindModel> ShapeActorRebindModel;

	/** Drives the list of active constraints. */
	const TSharedRef<FConstraintsListViewModel> ListViewModel;

	/** Selects a constraint's targets in the viewport, and its child whenever that constraint is selected. Declared after the list view model, whose selection it follows. */
	const TSharedRef<FConstraintsViewportSelectionViewModel> ViewportSelectionViewModel;

	/** Holds the constraints to bake and the bake settings. The list view pushes its selection in as the items to bake. */
	const TSharedRef<FBakeConstraintsViewModel> BakeViewModel;

	/** Authority for the objects the options details view edits. Declared after the creation and display-mode view models, which it listens to. */
	const TSharedRef<FConstraintsDetailsViewModel> DetailsViewModel;

	/** Bridges the UI to the in-viewport constraint visualization. */
	const TSharedRef<FConstraintsVisualizationInteropViewModel> VisualizationInteropViewModel;

	FConstraintsViewModels(
		FControlRigEditMode& InEditMode UE_LIFETIMEBOUND,
		const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel,
		FConstraintVisualizationManager& InVisualizationManager UE_LIFETIMEBOUND
		);

	//~ Begin FGCObject Interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject Interface
};
}
