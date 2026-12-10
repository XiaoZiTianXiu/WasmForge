// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialBridge/Slot/AvaMaterialBridgeSlotId.h"

FAvaMaterialBridgeSlotId::FAvaMaterialBridgeSlotId(int32 InSlotIndex)
	: Index(InSlotIndex)
{
}

FAvaMaterialBridgeSlotId::FAvaMaterialBridgeSlotId(FName InSlotName)
	: Name(InSlotName)
{
}

FAvaMaterialBridgeSlotId::FAvaMaterialBridgeSlotId(FName InSlotName, int32 InSlotIndex)
	: Name(InSlotName)
	, Index(InSlotIndex)
{
}

bool FAvaMaterialBridgeSlotId::IsValid() const
{
	return Name != NAME_None || Index != INDEX_NONE;
}
