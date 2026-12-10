// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Chaos/Deformable/ChaosDeformableSolverProxy.h"
#include "ChaosFlesh/FleshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "ChaosFlesh/ChaosDeformableTetrahedralComponent.h"


#include "FleshGeneratorComponent.generated.h"

class USkeletalGeneratorComponent;


/**
 * Flesh data generation component.
 */
UCLASS()
class UFleshGeneratorComponent : public UFleshComponent
{
	GENERATED_BODY()	
public:
	UFleshGeneratorComponent(const FObjectInitializer& ObjectInitializer);
	~UFleshGeneratorComponent();

	/** Applies component space transforms to the skeletal component driving the flesh simulation. */
    void Pose(USkeletalGeneratorComponent& InSkeletalComponent, const TArray<FTransform>& InComponentSpaceTransforms);
protected:
	//~ Begin UActorComponent Interface
	virtual void TickComponent(float DeltaTime, enum ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	//~ End UActorComponent Interface
};


/**
 * USkeletalGeneratorComponent data generation component.
 */
UCLASS()
class USkeletalGeneratorComponent : public USkeletalMeshComponent
{
	GENERATED_BODY()
public:
	USkeletalGeneratorComponent(const FObjectInitializer& ObjectInitializer);
	~USkeletalGeneratorComponent();
	void FlipSpaceBuffer();
};
