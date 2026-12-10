// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "EditMode/Models/ControlRigShapeActorReplacementTracker.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtr.h"

class UControlRig_ConstraintCreationMainOptionsObject;

namespace UE::ControlRigEditor
{
/**
 * Keeps the constraint creation options' child / parent references valid when control rig shape actors are recreated
 * (e.g. on undo / redo), which re-spawns them under new object paths and would otherwise leave the options pointing at
 * destroyed actors.
 *
 * It tracks the shape actors currently referenced by the options (via a FControlRigShapeActorReplacementTracker) and,
 * on recreation, rebinds each reference to its replacement or drops it when the control no longer has a shape.
 */
class FConstrainableShapeActorRebindModel : public FNoncopyable
{
public:

	explicit FConstrainableShapeActorRebindModel(UControlRig_ConstraintCreationMainOptionsObject* InOptionsObject);
	~FConstrainableShapeActorRebindModel();

private:

	TWeakObjectPtr<UControlRig_ConstraintCreationMainOptionsObject> Options;

	FControlRigShapeActorReplacementTracker Tracker;

	/** Rebuilds the tracked shape actor set from the options' current child / parent. */
	void RefreshTrackedActors();

	/** Rebinds (or drops) the options' child / parent references using the recreated shape actors. */
	void HandleShapeActorsReplaced(TConstArrayView<FControlRigShapeActorReplaceData> InReplaceData);
};
}
