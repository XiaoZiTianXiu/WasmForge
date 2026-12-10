// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/SMInstance/SMInstanceElementPrimitiveCustomDataInterface.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Elements/SMInstance/SMInstanceElementData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SMInstanceElementPrimitiveCustomDataInterface)

void USMInstanceElementPrimitiveCustomDataInterface::SetCustomData(const FTypedElementHandle& InElementHandle,
	TArrayView<const float> CustomDataFloats, bool bMarkRenderStateDirty)
{
	FSMInstanceManager SMInstance = SMInstanceElementDataUtil::GetSMInstanceFromHandle(InElementHandle);
	if (SMInstance)
	{
		SMInstance.GetISMComponent()->SetCustomData(SMInstance.GetISMInstanceIndex(), CustomDataFloats, bMarkRenderStateDirty);
	}
}

void USMInstanceElementPrimitiveCustomDataInterface::SetCustomDataValue(const FTypedElementHandle& InElementHandle,
	int32 CustomDataIndex, float CustomDataValue, bool bMarkRenderStateDirty)
{
	FSMInstanceManager SMInstance = SMInstanceElementDataUtil::GetSMInstanceFromHandle(InElementHandle);
	if (SMInstance)
	{
		SMInstance.GetISMComponent()->SetCustomDataValue(SMInstance.GetISMInstanceIndex(), CustomDataIndex, CustomDataValue, bMarkRenderStateDirty);
	}
}
