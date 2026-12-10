// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "GameFramework/Actor.h"
#include "AvaNullActor.generated.h"

class UAvaNullComponent;

/**
 * Null Actor (Empty Group)
 */
UCLASS(MinimalAPI, DisplayName = "Null Actor")
class AAvaNullActor : public AActor
{
	GENERATED_BODY()

public:
	static const FString DefaultLabel;

	AAvaNullActor();

#if WITH_EDITOR
	//~ Begin AActor
	virtual FString GetDefaultActorLabel() const override;
	//~ End AActor
#endif

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UAvaNullComponent> NullComponent;
};
