// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Core/CameraContextDataTable.h"
#include "EdGraph/EdGraphPin.h"

#define UE_API GAMEPLAYCAMERASUNCOOKEDONLY_API

namespace UE::Cameras
{

class FCameraContextDataPinTypeHelper
{
public:

	UE_API static FEdGraphPinType GetPinType(ECameraContextDataType DataType, ECameraContextDataContainerType DataContainerType, const UObject* DataTypeObject);
};

}  // namespace UE::Cameras

#undef UE_API

