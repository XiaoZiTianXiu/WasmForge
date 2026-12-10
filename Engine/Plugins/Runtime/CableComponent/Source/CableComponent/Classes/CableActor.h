// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "CableActor.generated.h"

/** An actor that renders a simulated cable */
UCLASS(MinimalAPI, hidecategories=(Input,Replication), showcategories=("Input|MouseInput", "Input|TouchInput"))
class ACableActor : public AActor
{
	GENERATED_UCLASS_BODY()

	/** Cable component that performs simulation and rendering */
	UPROPERTY(Category=Cable, VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<class UCableComponent> CableComponent;
};
