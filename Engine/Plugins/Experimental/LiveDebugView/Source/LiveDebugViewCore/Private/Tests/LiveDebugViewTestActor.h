// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"

#include "LiveDebugViewTestActor.generated.h"

/** LiveDebugView automation test actor: a location, a value to filter on, and a function that counts its calls. */
UCLASS(NotPlaceable, Transient, NotBlueprintable, HideDropdown)
class ALiveDebugViewTestActor : public AActor
{
	GENERATED_BODY()

public:
	ALiveDebugViewTestActor();

	UPROPERTY()
	float Health = 100.0f;

	/** Returns 1 and counts the call. */
	UFUNCTION(BlueprintPure, Category = "LiveDebugView|Tests")
	int32 GetCountedValue() const;

	static int32 CountedValueCalls;
};
