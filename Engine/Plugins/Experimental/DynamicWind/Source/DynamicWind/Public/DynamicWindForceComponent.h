// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/SphereComponent.h"
#include "CoreMinimal.h"
#include "PrimitiveSceneProxy.h"
#include "DynamicWindParameters.h"

#include "DynamicWindForceComponent.generated.h"

/**
 * Registers a dynamic wind force whose origin and radius follow this component's
 * world transform and SphereRadius. The custom scene proxy visualizes the selected force basis.
 *
 * Runtime-mutated force properties are BlueprintReadOnly; use the Set* accessors (or edit
 * in the details panel) so changes propagate to the subsystem. Direct writes are
 * not observed.
 */
UCLASS(ClassGroup = (DynamicWind), meta = (BlueprintSpawnableComponent),
       HideCategories = (Collision, Physics, Lighting, Rendering, Mobility, LOD,
                         Navigation, Tags, Cooking, Activation, ComponentTick,
                         Replication, ComponentReplication, AssetUserData))
class DYNAMICWIND_API UDynamicWindForceComponent : public USphereComponent
{
	GENERATED_BODY()

public:
	UDynamicWindForceComponent();

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetStrength(float InStrength);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetFalloffPower(float InFalloffPower);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetBaseStrengthMode(EDynamicWindBaseStrengthMode InMode);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetBasis(EDynamicWindForceBasis InBasis);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetSwirlCoreRadius(float InSwirlCoreRadius);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetConeAngle(float InConeAngle);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetHalfHeight(float InHalfHeight);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetTurbulenceScale(float InTurbulenceScale);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetTurbulenceRate(float InTurbulenceRate);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce")
	void SetLobeAmount(float InLobeAmount);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce|Propagation")
	void SetPropagationHistorySamples(int32 InSampleCount);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce|Propagation")
	void SetPropagationSpeed(float InPropagationSpeed);

	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce|Propagation")
	void SetPropagationCompression(float InPropagationCompression);

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	float GetStrength() const { return Strength; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	float GetFalloffPower() const { return FalloffPower; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	EDynamicWindBaseStrengthMode GetBaseStrengthMode() const { return BaseStrengthMode; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	EDynamicWindForceBasis GetBasis() const { return Basis; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	float GetSwirlCoreRadius() const { return SwirlCoreRadius; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	float GetConeAngle() const { return ConeAngleDegrees; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	float GetHalfHeight() const { return HalfHeight; }

	/** Authored half-height with the shapes that ignore it folded out. Single source of truth for
	 *  the proxy, the bounds and the GPU upload, which previously disagreed. */
	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	float GetEffectiveHalfHeight() const
	{
		return Basis == EDynamicWindForceBasis::Cone ? 0.0f : FMath::Max(HalfHeight, 0.0f);
	}

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	float GetTurbulenceScale() const { return TurbulenceScale; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	float GetTurbulenceRate() const { return TurbulenceRate; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce|Propagation")
	int32 GetPropagationHistorySamples() const { return PropagationHistorySamples; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce|Propagation")
	float GetPropagationSpeed() const { return PropagationSpeed; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce|Propagation")
	float GetPropagationCompression() const { return PropagationCompression; }

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	FVector GetLobeDirection() const
	{
		return Basis == EDynamicWindForceBasis::Swirl ? GetUpVector() : GetForwardVector();
	}

	UFUNCTION(BlueprintPure, Category = "DynamicWindForce")
	float GetLobeAmount() const { return LobeAmount; }

	/** Emits the component's configured event shape using Strength as peak pressure. Requires at least two propagation-history samples. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce|Event")
	void EmitEvent();

	/** Adds a propagated temporal event to this source. Requires at least two propagation-history samples. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce|Event")
	void EmitTemporalEvent(const FDynamicWindTemporalEventParameters& Event);

	/** Emits a Friedlander event using Strength with a 0.12-second duration and unit suction. Requires at least two propagation-history samples. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWindForce|Event")
	void TriggerShockwave();

protected:
	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce",
	          meta = (ClampMin = "0.0",
	                  Tooltip = "Pressure differential at force origin in pascals (Pa). Reference values: ~30 Pa = walking person, ~100 Pa = vehicle pass, ~500 Pa = grenade close-range, ~1000 Pa = strong shockwave. Multiplied by per-bone DragArea (m^2) at evaluation to produce force in newtons."))
	float Strength = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce",
	          meta = (ClampMin = "0.0", ClampMax = "4.0",
	                  EditCondition = "Basis != EDynamicWindForceBasis::Directional", EditConditionHides))
	float FalloffPower = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce")
	EDynamicWindBaseStrengthMode BaseStrengthMode = EDynamicWindBaseStrengthMode::Continuous;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce")
	EDynamicWindForceBasis Basis = EDynamicWindForceBasis::Radial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce",
		meta = (EditCondition = "BaseStrengthMode == EDynamicWindBaseStrengthMode::EventOnly && PropagationHistorySamples >= 2", EditConditionHides))
	EDynamicWindTemporalEventType EventType = EDynamicWindTemporalEventType::Friedlander;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce",
		meta = (ClampMin = "0.001", EditCondition = "BaseStrengthMode == EDynamicWindBaseStrengthMode::EventOnly && PropagationHistorySamples >= 2 && EventType != EDynamicWindTemporalEventType::Burst", EditConditionHides))
	float EventDuration = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce",
		meta = (ClampMin = "0.0", EditCondition = "BaseStrengthMode == EDynamicWindBaseStrengthMode::EventOnly && PropagationHistorySamples >= 2 && EventType == EDynamicWindTemporalEventType::Friedlander", EditConditionHides))
	float EventSuctionStrength = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce",
		meta = (ClampMin = "0.0", EditCondition = "BaseStrengthMode == EDynamicWindBaseStrengthMode::EventOnly && PropagationHistorySamples >= 2 && EventType == EDynamicWindTemporalEventType::Burst", EditConditionHides))
	float EventAttackTime = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce",
		meta = (ClampMin = "0.0", EditCondition = "BaseStrengthMode == EDynamicWindBaseStrengthMode::EventOnly && PropagationHistorySamples >= 2 && EventType == EDynamicWindTemporalEventType::Burst", EditConditionHides))
	float EventHoldTime = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce",
		meta = (ClampMin = "0.0", EditCondition = "BaseStrengthMode == EDynamicWindBaseStrengthMode::EventOnly && PropagationHistorySamples >= 2 && EventType == EDynamicWindTemporalEventType::Burst", EditConditionHides))
	float EventDecayTime = 0.2f;

	/** Extends the volume forward along the forward axis. Zero produces a sphere. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce", meta = (ClampMin = "0.0", EditCondition = "Basis != EDynamicWindForceBasis::Cone", EditConditionHides))
	float HalfHeight = 0.0f;

	/** Radius at which swirl tangential speed peaks, in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce", meta = (ClampMin = "1.0", EditCondition = "Basis == EDynamicWindForceBasis::Swirl", EditConditionHides))
	float SwirlCoreRadius = 100.0f;

	/** Cone half-angle in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce", meta = (ClampMin = "1.0", ClampMax = "89.0", EditCondition = "Basis == EDynamicWindForceBasis::Cone", EditConditionHides))
	float ConeAngleDegrees = 30.0f;

	/** 0 = spherical wave, 1 = maximum directional speed and amplitude bias. Radial basis only. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce", meta = (ClampMin = "0.0", ClampMax = "1.0", EditCondition = "Basis == EDynamicWindForceBasis::Radial", EditConditionHides))
	float LobeAmount = 0.0f;

	/** Multiplier for per-force turbulence amplitude. 0 = smooth, 1 = default, 4 = strong. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float TurbulenceScale = 1.0f;

	/** Multiplier for per-force turbulence rate. 1 = default, 4 = faster variation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float TurbulenceRate = 1.0f;

	/** Number of states retained for finite-speed propagation. Fewer than two disables history and uses the fast path. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce|Propagation", meta = (ClampMin = "0", ClampMax = "255"))
	int32 PropagationHistorySamples = 0;

	/** Propagation speed in centimeters per second. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce|Propagation", meta = (ClampMin = "1000.0", ClampMax = "100000.0", UIMin = "1000.0", UIMax = "100000.0", EditCondition = "PropagationHistorySamples >= 2", EditConditionHides))
	float PropagationSpeed = UE::DynamicWind::DefaultPropagationSpeed;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DynamicWindForce|Propagation", meta = (ClampMin = "0.0", EditCondition = "PropagationHistorySamples >= 2", EditConditionHides))
	float PropagationCompression = 0.0f;

	//~ Begin UActorComponent Interface
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void BeginDestroy() override;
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
	FDynamicWindForceParameters BuildParameters() const;
	FDynamicWindTemporalEventParameters BuildEventParameters() const;

	UPROPERTY(Transient, NonTransactional)
	FDynamicWindForceHandle Handle;
};
