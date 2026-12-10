// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Core/CameraOperation.h"

namespace UE::Cameras
{

FCameraOperationTypeID FCameraOperationTypeID::RegisterNew()
{
	static uint32 NextID = (uint32)EBuiltInCameraOperationTypes::MAX + 1;
	return FCameraOperationTypeID(NextID++);
}

}  // namespace UE::Cameras

