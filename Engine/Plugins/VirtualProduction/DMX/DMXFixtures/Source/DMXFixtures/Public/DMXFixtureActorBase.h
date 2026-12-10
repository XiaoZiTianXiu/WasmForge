// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"

#include "DMXFixtureActorBase.generated.h"

struct FDMXNormalizedAttributeValueMap;
class UDMXComponent;


UCLASS()
class DMXFIXTURES_API ADMXFixtureActorBase
	: public AActor
{
	GENERATED_BODY()

public:
	ADMXFixtureActorBase();

	/** Pushes DMX Values to the Fixture. Expects normalized values in the range of 0.0f - 1.0f */
	UFUNCTION(BlueprintCallable, Category = "DMX Fixture")
	virtual void PushNormalizedValuesPerAttribute(const FDMXNormalizedAttributeValueMap& ValuePerAttributeMap);

	UFUNCTION(BlueprintCallable, Category = "DMX Fixture")
	void InterpolateDMXComponents(float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "DMX Light Fixture")
	TObjectPtr<UDMXComponent> DMX;
};
