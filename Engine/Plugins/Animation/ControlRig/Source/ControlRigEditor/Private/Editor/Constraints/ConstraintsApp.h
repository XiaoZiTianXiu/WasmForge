// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commands/ConstraintsCommandBinder.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "ViewModels/ConstraintsViewModels.h"
#include "Views/ConstraintsViews.h"

class FControlRigEditMode;

namespace UE::ControlRigEditor
{
class FConstraintVisualizationManager;
class FRigSelectionViewModel;

/** Construction inputs for FConstraintsApp, bundling the references its view models depend on. */
struct FConstraintsAppArgs
{
	/** The edit mode that owns the constraints UI. */
	FControlRigEditMode& EditMode;
	/** The viewport control selection, shared with the rest of the edit mode UI. */
	TSharedRef<FRigSelectionViewModel> SelectionViewModel;
	/** The in-viewport constraint visualization the UI can enable / disable. */
	FConstraintVisualizationManager& VisualizationManager;

	FConstraintsAppArgs(
		FControlRigEditMode& InEditMode UE_LIFETIMEBOUND,
		const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel,
		FConstraintVisualizationManager& InVisualizationManager UE_LIFETIMEBOUND
		)
		: EditMode(InEditMode)
		, SelectionViewModel(InSelectionViewModel)
		, VisualizationManager(InVisualizationManager)
	{}
};

/** Owns the constraints window UX: the view models and the command binder that drives them. */
class FConstraintsApp : public FNoncopyable
{
public:

	explicit FConstraintsApp(const FConstraintsAppArgs& InArgs);

	const FConstraintsViewModels& GetViewModels() const { return ViewModels; }
	const FConstraintsCommandBinder& GetCommandBinder() const { return CommandBinder; }
	const FConstraintsViews& GetViews() const { return Views; }

private:

	/** Owns every view model used by the constraints edition UI. Declared first so the binder can reference it. */
	FConstraintsViewModels ViewModels;

	/** Binds the constraints editor commands to the view models above. */
	FConstraintsCommandBinder CommandBinder;

	/** Owns the views (notifications, dialogs) that react to the view models. */
	FConstraintsViews Views;
};
}
