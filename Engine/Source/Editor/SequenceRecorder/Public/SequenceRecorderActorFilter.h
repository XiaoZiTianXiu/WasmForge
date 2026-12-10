// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Templates/SubclassOf.h"
#include "GameFramework/Actor.h"
#include "SequenceRecorderActorFilter.generated.h"

USTRUCT()
struct FSequenceRecorderActorFilter
{
	GENERATED_BODY()

	/** Actor classes to accept for recording */
	UPROPERTY(EditAnywhere, Category="Actor Filter")
	TArray<TSubclassOf<AActor>> ActorClassesToRecord;
};
