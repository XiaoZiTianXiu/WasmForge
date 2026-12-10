// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/CapsuleComponent.h"
#include "CoreMinimal.h"
#include "DynamicWindParameters.h"

#include "DynamicWindPushCapsuleComponent.generated.h"

/**
 * Registers a dynamic wind push capsule whose endpoints follow this component's world
 * transform and CapsuleHalfHeight. Inherits from UCapsuleComponent so the engine's
 * built-in shape rendering and resize handles work without a custom visualizer.
 *
 * Push capsules deflect bones outward when an instance overlaps the capsule volume.
 * Strength and PenetrationFalloff are BlueprintReadOnly; use the Set* accessors (or
 * edit in the details panel) so changes propagate to the subsystem. Direct writes are
 * not observed.
 */
UCLASS(ClassGroup = (DynamicWind), meta = (BlueprintSpawnableComponent),
       HideCategories = (Collision, Physics, Lighting, Rendering, Mobility, LOD,
                         Navigation, Tags, Cooking, Activation, ComponentTick,
                         Replication, ComponentReplication, AssetUserData))
class DYNAMICWIND_API UDynamicWindPushCapsuleComponent : public UCapsuleComponent
{
	GENERATED_BODY()

public:
	UDynamicWindPushCapsuleComponent();

	UFUNCTION(BlueprintCallable, Category = "DynamicWind|PushCapsule")
	void SetStrength(float InStrength);

	UFUNCTION(BlueprintCallable, Category = "DynamicWind|PushCapsule")
	void SetPenetrationFalloff(float InPenetrationFalloff);

	UFUNCTION(BlueprintPure, Category = "DynamicWind|PushCapsule")
	float GetStrength() const { return Strength; }

	UFUNCTION(BlueprintPure, Category = "DynamicWind|PushCapsule")
	float GetPenetrationFalloff() const { return PenetrationFalloff; }

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWind|PushCapsule",
	          meta = (ClampMin = "0.0"))
	float Strength = 1000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWind|PushCapsule",
	          meta = (ClampMin = "0.0"))
	float PenetrationFalloff = 1.0f;

	//~ Begin UActorComponent Interface
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	//~ End UActorComponent Interface

	//~ Begin USceneComponent Interface
	virtual void OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags,
	                               ETeleportType Teleport = ETeleportType::None) override;
	//~ End USceneComponent Interface

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	void RegisterWithSubsystem();
	void UnregisterFromSubsystem();
	void PushUpdate();

	FDynamicWindPushCapsuleParameters BuildParameters() const;

	UPROPERTY(Transient, NonTransactional)
	FDynamicWindPushCapsuleHandle Handle;
};
