// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "RigidPhysics/RigidMaterialIndex.h"

#if UE_RIGIDPHYSICS_API_ENABLED

namespace UE::Physics
{
	FMaterialIndex::FMaterialIndex(const uint16 InIndex)
		: Index(InIndex)
	{
	}

	FMaterialIndex::operator uint16() const
	{
		return Index;
	}
} // namespace UE::Physics

#endif // UE_RIGIDPHYSICS_API_ENABLED
