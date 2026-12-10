// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigEditModeUtils.h"

#include "ControlRig.h"
#include "EditMode/ControlRigEditMode.h"

namespace UE::ControlRigEditor
{
FInitialSpacePickerSelection DetermineInitialSpacePickerSelection(FControlRigEditMode& InEditMode)
{
	TMap<UControlRig*, TArray<FRigElementKey>> RigToControlsMap;
	InEditMode.GetAllSelectedControls(RigToControlsMap);

	FInitialSpacePickerSelection Result;
	Algo::TransformIf(RigToControlsMap, Result.WeakHierarchyToControlsMap,
		[](const TTuple<UControlRig*, TArray<FRigElementKey>>& RigToControlPair)
		{
			return
				RigToControlPair.Key &&
				RigToControlPair.Key->GetHierarchy();
		},
		[](const TTuple<UControlRig*, TArray<FRigElementKey>>& RigToControlPair)
		{
			return MakeTuple(
				TWeakObjectPtr<URigHierarchy>(RigToControlPair.Key->GetHierarchy()),
				RigToControlPair.Value);
		});

	return Result;
}

}
