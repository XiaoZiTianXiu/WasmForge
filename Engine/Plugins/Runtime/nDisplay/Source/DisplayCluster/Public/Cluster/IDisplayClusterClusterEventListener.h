// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Cluster/DisplayClusterClusterEvent.h"
#include "UObject/Interface.h"
#include "IDisplayClusterClusterEventListener.generated.h"



UINTERFACE()
class DISPLAYCLUSTER_API UDisplayClusterClusterEventListener
	: public UInterface
{
	GENERATED_BODY()

public:
	UDisplayClusterClusterEventListener(const FObjectInitializer& ObjectInitializer)
		: Super(ObjectInitializer)
	{ }
};

 
/**
 * Interface for cluster event listeners. Implement it in a Blueprint or C++ class and register the object with
 * UDisplayClusterBlueprintLib::AddClusterEventListener. Events arrive on the game thread at the cluster frame sync
 * after they were emitted, on every node.
 *
 * Python classes can't implement this interface. From Python, bind to the delegates of a
 * DisplayClusterClusterEventReceiver instead, and keep a reference to it:
 *
 *     receiver = unreal.DisplayClusterClusterEventReceiver()
 *     receiver.on_cluster_event_json.add_callable(lambda event: print(event.name, event.parameters))
 */
class DISPLAYCLUSTER_API IDisplayClusterClusterEventListener
{
	GENERATED_BODY()

public:
	// React on incoming JSON cluster events
	UFUNCTION(BlueprintImplementableEvent, Category = "NDisplay")
	void OnClusterEventJson(const FDisplayClusterClusterEventJson& Event);

	// React on incoming binary cluster events
	UFUNCTION(BlueprintImplementableEvent, Category = "NDisplay")
	void OnClusterEventBinary(const FDisplayClusterClusterEventBinary& Event);
};
