// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Object/ObjectElementObjectInterface.h"
#include "Elements/Object/ObjectElementData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ObjectElementObjectInterface)

UObject* UObjectElementObjectInterface::GetObject(const FTypedElementHandle& InElementHandle)
{
	return ObjectElementDataUtil::GetObjectFromHandle(InElementHandle);
}

