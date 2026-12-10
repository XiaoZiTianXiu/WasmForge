// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "UObject/WeakObjectPtr.h"

class FControlRigEditMode;
class UControlRig;
class URigHierarchy;
struct FRigElementKey;

namespace UE::ControlRigEditor
{
struct FInitialSpacePickerSelection
{
	/** 
	 * All selected controls per rig, covering every selected rig. Used by the
	 * floating space picker so multi-rig selections are represented correctly. 
	 */
	TMap<TWeakObjectPtr<URigHierarchy>, TArray<FRigElementKey>> WeakHierarchyToControlsMap;

	bool IsValid() const { return !WeakHierarchyToControlsMap.IsEmpty(); }
};

/** @return The initial hierarchy and controls to select when constructing SRigSpaceEditor. */
FInitialSpacePickerSelection DetermineInitialSpacePickerSelection(FControlRigEditMode& InEditMode);
}
