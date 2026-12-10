// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DynamicRHI.h"
#include "RHIResources.h"

namespace UE::RHICore
{
	inline uint32 GetCombinedArrayIndex(const FRHITextureDesc& Desc, uint32 FaceIndex, uint32 ArrayIndex)
	{
		if (Desc.IsTextureCube())
		{
			return FaceIndex + ArrayIndex * 6;
		}

		if (Desc.IsTextureArray())
		{
			return ArrayIndex;
		}

		return 0;
	}

	inline uint32 GetLockArrayIndex(const FRHITextureDesc& Desc, const FRHILockTextureArgs& Arguments)
	{
		return GetCombinedArrayIndex(Desc, Arguments.FaceIndex, Arguments.ArrayIndex);
	}
}
