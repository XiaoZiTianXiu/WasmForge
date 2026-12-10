// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "RigidPhysics/RigidFwd.h"

#if UE_RIGIDPHYSICS_API_ENABLED
#include "RigidPhysics/RigidFactory.h"
#include "RigidPhysics/RigidScene.h"
#include "RigidPhysics/RigidBody.h"
#endif

#include "GameFramework/Actor.h"
#include "RigidPhysicsSceneState.generated.h"
USTRUCT()
struct FRigidPhysicsSceneDataflowState
{
	GENERATED_BODY()
public:
#if UE_RIGIDPHYSICS_API_ENABLED
	UE::Physics::FRigidSceneHandle Handle;
#endif
};
