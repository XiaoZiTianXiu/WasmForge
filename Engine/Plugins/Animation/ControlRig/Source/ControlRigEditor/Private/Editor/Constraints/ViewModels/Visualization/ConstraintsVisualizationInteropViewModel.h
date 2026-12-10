// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtr.h"

class UTickableConstraint;

namespace UE::ControlRigEditor
{
class FConstraintsListViewModel;
class FConstraintVisualizationManager;

/** Bridges the constraints UX to the in-viewport constraint visualization: enable / disable, and syncs list selection with highlights. */
class FConstraintsVisualizationInteropViewModel : public FNoncopyable
{
public:

	FConstraintsVisualizationInteropViewModel(
		FConstraintVisualizationManager& InVisualizationManager UE_LIFETIMEBOUND,
		const TSharedRef<FConstraintsListViewModel>& InListViewModel
		);
	~FConstraintsVisualizationInteropViewModel();

	/** @return Whether constraints are currently visualized in the viewport. */
	bool IsVisualizationEnabled() const;
	/** Enables or disables the in-viewport constraint visualization. */
	void SetVisualizationEnabled(bool bEnabled);
	/** Flips the in-viewport constraint visualization between enabled and disabled. */
	void ToggleVisualization();

	/** Opens the editor settings at the Control Rig Edit Mode section, where the visualization is configured. */
	void OpenVisualizationSettings();

private:

	FConstraintVisualizationManager& VisualizationManager;

	const TSharedRef<FConstraintsListViewModel> ListViewModel;

	/** Guards against the highlight <-> selection sync re-entering itself and looping. */
	bool bIsUpdatingHighlights = false;

	/** Mirrors the visualization's highlighted constraints into the list selection. */
	void OnHighlightedItemsChanged();
	/** Mirrors the list selection into the visualization's highlighted constraints. */
	void OnListSelectionChanged(TConstArrayView<TWeakObjectPtr<UTickableConstraint>> InSelectedConstraints);
};
}
