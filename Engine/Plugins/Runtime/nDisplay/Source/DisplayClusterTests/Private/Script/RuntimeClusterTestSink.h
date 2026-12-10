// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Cluster/DisplayClusterClusterEvent.h"
#include "UObject/Object.h"

#include "RuntimeClusterTestSink.generated.h"

/** Records the events a UDisplayClusterClusterEventReceiver broadcasts (DisplayCluster.Script.RuntimeCluster). */
UCLASS(Transient)
class UDisplayClusterRuntimeClusterTestSink : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void OnJsonEvent(const FDisplayClusterClusterEventJson& Event)
	{
		JsonEvents.Add(Event);
	}

	UFUNCTION()
	void OnBinaryEvent(const FDisplayClusterClusterEventBinary& Event)
	{
		BinaryEvents.Add(Event);
	}

	TArray<FDisplayClusterClusterEventJson> JsonEvents;
	TArray<FDisplayClusterClusterEventBinary> BinaryEvents;
};
