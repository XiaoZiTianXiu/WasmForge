// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Deformable/ChaosDeformableSolverProxy.h"
#include "Chaos/Deformable/ChaosDeformableCollisionsProxy.h"
#include "ChaosFlesh/ChaosDeformablePhysicsComponent.h"
#include "Components/SceneComponent.h"
#include "UObject/ObjectMacros.h"

#include "ChaosDeformableCollisionsComponent.generated.h"

class UStaticMeshComponent;


/**
*	UDeformableCollisionsComponent
*/
UCLASS(meta = (BlueprintSpawnableComponent))
class CHAOSFLESHENGINE_API UDeformableCollisionsComponent : public UDeformablePhysicsComponent
{
	GENERATED_UCLASS_BODY()

public:
	typedef Chaos::Softs::FDataMapValue FDataMapValue;
	typedef Chaos::Softs::FThreadingProxy FThreadingProxy;
	typedef Chaos::Softs::FCollisionManagerProxy FCollisionThreadingProxy;

	~UDeformableCollisionsComponent() {}

	/** Simulation Interface*/
	virtual FThreadingProxy* NewProxy() override;
	virtual FDataMapValue NewDeformableData() override;

	UFUNCTION(BlueprintCallable, Category = "Physics")
	void AddStaticMeshComponent(UStaticMeshComponent* StaticMeshComponent);
	
	UFUNCTION(BlueprintCallable, Category = "Physics")
	void RemoveStaticMeshComponent(UStaticMeshComponent* StaticMeshComponent);

	UPROPERTY(BlueprintReadOnly, Category = "Physics")
	TArray<TObjectPtr<UStaticMeshComponent>>  CollisionBodies;

protected:
	TArray<UStaticMeshComponent*> RemovedBodies;
	TArray<UStaticMeshComponent*> AddedBodies;

	TMap<TObjectPtr<UObject>, FThreadingProxy*> CollisionsMap;
	TMap<TObjectPtr<UStaticMeshComponent>, TArray<FTransform>> CollisionBodiesPrevXf;
};
