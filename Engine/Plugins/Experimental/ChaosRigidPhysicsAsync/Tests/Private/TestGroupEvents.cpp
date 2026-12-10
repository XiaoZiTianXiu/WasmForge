// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include <catch2/catch_test_macros.hpp>

#if UE_RIGIDPHYSICS_API_ENABLED

#include "RigidPhysics/RigidSceneRegistry.h"

GROUP_BEFORE_EACH(Catch::DefaultGroup)
{
	UE::Physics::FRigidSceneRegistry::GetInstance().Reset();
}

#endif // UE_RIGIDPHYSICS_API_ENABLED
