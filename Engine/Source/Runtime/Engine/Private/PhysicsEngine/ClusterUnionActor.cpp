// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "PhysicsEngine/ClusterUnionActor.h"

#include "PhysicsEngine/ClusterUnionComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ClusterUnionActor)

AClusterUnionActor::AClusterUnionActor(const FObjectInitializer& ObjectInitializer)
	: AActor(ObjectInitializer)
{
	ClusterUnion = CreateDefaultSubobject<UClusterUnionComponent>(TEXT("ClusterUnion"));
	SetRootComponent(ClusterUnion);

	SetRemoteRoleForBackwardsCompat(ROLE_SimulatedProxy);
	bReplicates = true;
	SetReplicatingMovement(true);
}