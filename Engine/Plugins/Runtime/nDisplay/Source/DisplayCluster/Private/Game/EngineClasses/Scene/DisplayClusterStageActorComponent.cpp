// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/DisplayClusterStageActorComponent.h"
#include "DisplayClusterRootActor.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"

void UDisplayClusterStageActorComponent::SetRootActor(ADisplayClusterRootActor* InRootActor)
{
#if WITH_EDITOR
	Modify();
#endif
	
	RootActor = InRootActor;
}

const TSoftObjectPtr<ADisplayClusterRootActor>& UDisplayClusterStageActorComponent::GetRootActor() const
{
	return RootActor;
}