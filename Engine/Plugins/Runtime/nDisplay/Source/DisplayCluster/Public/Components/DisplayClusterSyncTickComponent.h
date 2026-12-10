// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/ActorComponent.h"
#include "DisplayClusterSyncTickComponent.generated.h"


/**
 * Helper component to trigger nDisplay sync for Tick sync group
 */
UCLASS(ClassGroup = (DisplayCluster), meta = (BlueprintSpawnableComponent, DisplayName = "NDisplay Sync Tick"))
class DISPLAYCLUSTER_API UDisplayClusterSyncTickComponent
	: public UActorComponent
{
	GENERATED_BODY()

public:
	UDisplayClusterSyncTickComponent(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
};
