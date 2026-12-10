// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialCache/MaterialCacheDescriptor.h"

FMaterialCacheDescriptor PackMaterialCacheDescriptor(uint32 TagOffset, uint32 UVChannel)
{
	FMaterialCacheDescriptor Out{};
	Out.TagOffset = TagOffset;
	Out.UVChannel = UVChannel;
	return Out;
}
