// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "ClusterUnionActor.generated.h"

class UClusterUnionComponent;

/**
 * A lightweight actor that can be used to own a cluster union component.
 */
UCLASS(MinimalAPI)
class AClusterUnionActor : public AActor
{
	GENERATED_BODY()
public:
	ENGINE_API AClusterUnionActor(const FObjectInitializer& ObjectInitializer);

	UFUNCTION()
	UClusterUnionComponent* GetClusterUnionComponent() const { return ClusterUnion; }

protected:
	/** The pivot used while building. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cluster Union")
	TObjectPtr<UClusterUnionComponent> ClusterUnion;
};
