// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::Chaos::ClothAsset
{
	enum class EClothPatternVertexType : uint8
	{
		Sim2D = 0,
		Sim3D = 1,
		Render = 2
	};
}

