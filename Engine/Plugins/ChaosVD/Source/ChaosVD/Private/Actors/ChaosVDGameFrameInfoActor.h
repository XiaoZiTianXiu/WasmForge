// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Actors/ChaosVDDataContainerBaseActor.h"
#include "GameFramework/Actor.h"
#include "UObject/ObjectPtr.h"

#include "ChaosVDGameFrameInfoActor.generated.h"

class UChaosVDGenericDebugDrawDataComponent;
class UChaosVDSceneQueryDataComponent;

/** Actor that contains game frame related data */
UCLASS(NotBlueprintable, NotPlaceable)
class AChaosVDGameFrameInfoActor : public AChaosVDDataContainerBaseActor
{
	GENERATED_BODY()

public:
	AChaosVDGameFrameInfoActor();
};
