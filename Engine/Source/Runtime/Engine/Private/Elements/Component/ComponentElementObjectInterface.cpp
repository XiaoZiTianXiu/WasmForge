// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Component/ComponentElementObjectInterface.h"
#include "Elements/Component/ComponentElementData.h"
#include "Components/ActorComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ComponentElementObjectInterface)

UObject* UComponentElementObjectInterface::GetObject(const FTypedElementHandle& InElementHandle)
{
	return ComponentElementDataUtil::GetComponentFromHandle(InElementHandle);
}

