// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Units/Hierarchy/RigUnit_SetControlDrivenList.h"

#include "Rigs/RigHierarchyController.h"
#include "Units/RigUnitContext.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_SetControlDrivenList)

FRigUnit_GetControlDrivenList_Execute()
{
    DECLARE_SCOPE_HIERARCHICAL_COUNTER_RIGUNIT()

    Driven.Reset();

	const URigHierarchy* Hierarchy = ExecuteContext.Hierarchy;
	if (Hierarchy)
	{
		if (CachedControlIndex.UpdateCache(FRigElementKey(Control, ERigElementType::Control), Hierarchy))
		{
			if (const FRigControlElement* ControlElement = Hierarchy->GetChecked<FRigControlElement>(CachedControlIndex))
			{
				const FControlSettingsData& ControlSettingsData = Hierarchy->GetControlSettingsData(ControlElement);
				Driven = ControlSettingsData.DrivenControls;
			}
		}
	}
}

FRigUnit_SetControlDrivenList_Execute()
{
    DECLARE_SCOPE_HIERARCHICAL_COUNTER_RIGUNIT()
	URigHierarchy* Hierarchy = ExecuteContext.Hierarchy;
	if (Hierarchy)
	{
		if (CachedControlIndex.UpdateCache(FRigElementKey(Control, ERigElementType::Control), Hierarchy))
		{
			if (FRigControlElement* ControlElement = Hierarchy->GetChecked<FRigControlElement>(CachedControlIndex))
			{
				FControlSettingsData& ControlSettingsData = Hierarchy->GetControlSettingsData(ControlElement);
				if(ControlSettingsData.DrivenControls != Driven)
				{
					Swap(ControlSettingsData.DrivenControls, ControlSettingsData.PreviouslyDrivenControls);
					ControlSettingsData.DrivenControls = Driven;
					Hierarchy->Notify(ERigHierarchyNotification::ControlDrivenListChanged, ControlElement);
				}
			}
		}
	}
}

