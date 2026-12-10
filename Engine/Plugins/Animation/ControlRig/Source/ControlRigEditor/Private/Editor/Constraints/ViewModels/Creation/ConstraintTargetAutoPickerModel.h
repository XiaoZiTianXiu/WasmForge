// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class UControlRig_ConstraintCreationMainOptionsObject;

namespace UE::ControlRigEditor
{
class FConstraintCreationViewModel;
class FConstraintsAutoModeViewModel;
class FSelectionOrderViewModel;

/**
 * Auto-fills a constraint creation target (child or parent) from the viewport control selection.
 *
 * While the auto mode is Cycle, each new viewport selection becomes the parent and the previously selected target
 * slides down to be the child, so the user can build a constraint just by selecting controls in order instead of
 * opening the target picker.
 */
class FConstraintTargetAutoPickerModel : public FNoncopyable
{
public:
	
	FConstraintTargetAutoPickerModel(
		UControlRig_ConstraintCreationMainOptionsObject* InOptions,
		const TSharedRef<FConstraintsAutoModeViewModel>& InAutoModeViewModel,
		const TSharedRef<FSelectionOrderViewModel>& InSelectionOrderViewModel
		);
	~FConstraintTargetAutoPickerModel();

private:
	
	/** The constraint creation options whose child / parent this model fills. */
	TWeakObjectPtr<UControlRig_ConstraintCreationMainOptionsObject> Options;

	/** Source of the current auto mode and its change notification. */
	TSharedRef<FConstraintsAutoModeViewModel> AutoModeViewModel;

	/** Source of the selection change notification that triggers a Cycle re-fill. */
	TSharedRef<FSelectionOrderViewModel> SelectionOrderViewModel;

	bool bIsMakingEdit = false;
	/**
	 * Rolling history of the most recently selected actors for Cycle mode. Unlike SelectionOrder this deliberately keeps
	 * deselected actors (so the previous target remains the child), trimmed to the two most recent selections.
	 */
	TArray<TWeakObjectPtr<AActor>> CycleOrder;

	/** Reacts to the auto mode changing by seeding the moded target(s) once from the current selection. */
	void OnAutoModeChanged();
	/**  */
	void OnChildrenChanged();

	/** Re-fills the moded target(s) when the tracked selection order changes (the order view model already coalesced it). */
	void OnSelectionOrderChanged();
	/** Re-fills the moded target(s) from the current selection (controls and actors). */
	void RefreshAutoFilledTargets();
};
}