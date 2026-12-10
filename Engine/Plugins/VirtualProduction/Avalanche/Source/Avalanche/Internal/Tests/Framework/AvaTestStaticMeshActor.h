// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "AvaTestStaticMeshActor.generated.h"

class UStaticMeshComponent;

UCLASS(NotPlaceable, Hidden, DisplayName = "Motion Design Test Static Mesh Actor")
class AAvaTestStaticMeshActor : public AActor
{
	GENERATED_BODY()

public:
	AAvaTestStaticMeshActor();

	UStaticMeshComponent* GetMeshComponent() const { return StaticMeshComponent; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Motion Design")
	TObjectPtr<UStaticMeshComponent> StaticMeshComponent = nullptr;
	
private:
	TWeakObjectPtr<UWorld> WorldWeak;
	TWeakObjectPtr<AAvaTestStaticMeshActor> TestStaticMeshActor;
};
