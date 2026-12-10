// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "RigidPhysics/RigidFwd.h"

#if UE_RIGIDPHYSICS_API_ENABLED

UE_EXPERIMENTAL(5.8, "The new Chaos API is experimental")
namespace UE::Physics
{
	class FMaterialIndex
	{
	public:
		FMaterialIndex(const uint16 InIndex);
		operator uint16() const;

	private:
		uint16 Index = INDEX_NONE;
	};
} // namespace UE::Physics

#endif // UE_RIGIDPHYSICS_API_ENABLED
