// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "StructUtils/InstancedStruct.h"
#include "AnimGenOfflineCharacterPlaybackFixtures.generated.h"

class USkeletalMeshComponent;

UCLASS(Hidden)
class AAnimGenOfflineCharacterTestActor : public AActor
{
	GENERATED_BODY()

public:
	AAnimGenOfflineCharacterTestActor();

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> MainBody;

	UPROPERTY(EditAnywhere, Category = "Test")
	FInstancedStruct InstancePayload;

};
