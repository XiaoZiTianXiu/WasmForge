// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::MovieScene
{

struct FVariantPropertyTypeIndex
{
	FVariantPropertyTypeIndex() : Index(255) {}

	bool IsValid() const
	{
		return Index != 255;
	}

	uint8 Index = 255;
};

} // namespace UE::MovieScene