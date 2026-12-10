// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RemoveComponentScope.h"

#include "LevelSnapshotsModule.h"

#include "Components/ActorComponent.h"

UE::LevelSnapshots::Private::FRemoveComponentScope::FRemoveComponentScope(UActorComponent* RemovedComponent)
	:
	Params({ RemovedComponent->GetOwner(), RemovedComponent->GetFName(), RemovedComponent })
{
	FLevelSnapshotsModule::GetInternalModuleInstance().OnPreRemoveComponent(RemovedComponent);
}

UE::LevelSnapshots::Private::FRemoveComponentScope::~FRemoveComponentScope()
{
	FLevelSnapshotsModule::GetInternalModuleInstance().OnPostRemoveComponent(Params);
}
