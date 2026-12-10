// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateBindingDataHandle.h"

FSceneStateBindingDataHandle FSceneStateBindingDataHandle::MakeExternalDataHandle(const FExternalData& InExternalData)
{
	// Shift by 8 to differentiate an external data type from the internal ones
	FSceneStateBindingDataHandle DataHandle;
	DataHandle.Type = static_cast<uint16>(InExternalData.Type) << 8;
	DataHandle.Index = GetIndexSafeChecked(InExternalData.Index);
	DataHandle.SubIndex = GetIndexSafeChecked(InExternalData.SubIndex);
	return DataHandle;
}
