// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintsViewModels.h"

#include "BakeConstraintsViewModel.h"
#include "ConstraintsDetailsViewModel.h"
#include "Creation/ActorPickingViewModel.h"
#include "Creation/ConstraintCreationViewModel.h"
#include "Creation/ConstraintTargetAutoPickerModel.h"
#include "Creation/ConstraintsAutoModeViewModel.h"
#include "Creation/SelectionOrderViewModel.h"
#include "Editor/Constraints/Data/ConstraintCreationMainOptionsObject.h"
#include "Editor/Constraints/Models/ConstrainableShapeActorRebindModel.h"
#include "List/ConstraintsListViewModel.h"
#include "Viewport/ConstraintsViewportSelectionViewModel.h"
#include "Visualization/ConstraintsVisualizationInteropViewModel.h"

namespace UE::ControlRigEditor
{
FConstraintsViewModels::FConstraintsViewModels(
	FControlRigEditMode& InEditMode,
	const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel,
	FConstraintVisualizationManager& InVisualizationManager
	)
	: OptionsObject(NewObject<UControlRig_ConstraintCreationMainOptionsObject>(GetTransientPackageAsObject(), UControlRig_ConstraintCreationMainOptionsObject::StaticClass(), NAME_None, EObjectFlags::RF_Transactional))
	, SelectionViewModel(InSelectionViewModel)
	, SelectionOrderViewModel(MakeShared<FSelectionOrderViewModel>(SelectionViewModel))
	, ActorPickingViewModel(MakeShared<FActorPickingViewModel>(OptionsObject, SelectionOrderViewModel))
	, CreationViewModel(MakeShared<FConstraintCreationViewModel>(OptionsObject))
	, AutoModeViewModel(MakeShared<FConstraintsAutoModeViewModel>())
	, TargetAutoPicker(MakeShared<FConstraintTargetAutoPickerModel>(OptionsObject, AutoModeViewModel, SelectionOrderViewModel))
	, ShapeActorRebindModel(MakeShared<FConstrainableShapeActorRebindModel>(OptionsObject))
	, ListViewModel(MakeShared<FConstraintsListViewModel>(SelectionViewModel))
	, ViewportSelectionViewModel(MakeShared<FConstraintsViewportSelectionViewModel>(InEditMode, ListViewModel))
	, BakeViewModel(MakeShared<FBakeConstraintsViewModel>())
	, DetailsViewModel(MakeShared<FConstraintsDetailsViewModel>(CreationViewModel))
	, VisualizationInteropViewModel(MakeShared<FConstraintsVisualizationInteropViewModel>(InVisualizationManager, ListViewModel))
{}

void FConstraintsViewModels::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(OptionsObject);
}

FString FConstraintsViewModels::GetReferencerName() const
{
	return TEXT("FConstraintsViewModels");
}
}
