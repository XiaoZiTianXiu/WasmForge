// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "Particles/ParticlePerfStats.h"
#include "FXCommon.h"

#include "FXSystemComponent.generated.h"

/** Parameters controlling the spawning behavior of FX systems via the SpawnSystemAtLocation and SpawnSystemAttached. */
USTRUCT(BlueprintType)
struct FFXSystemSpawnParameters
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Effects|Components|ParticleSystem")
	TObjectPtr<const UObject> WorldContextObject;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects|Components|ParticleSystem")
	TObjectPtr<UFXSystemAsset> SystemTemplate;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects|Components|ParticleSystem")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects|Components|ParticleSystem")
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects|Components|ParticleSystem")
	FVector Scale = FVector(1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Effects|Components|ParticleSystem")
	TObjectPtr<USceneComponent> AttachToComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Effects|Components|ParticleSystem")
	FName AttachPointName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Effects|Components|ParticleSystem")
	TEnumAsByte<EAttachLocation::Type> LocationType = EAttachLocation::KeepWorldPosition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects|Components|ParticleSystem")
	bool bAutoDestroy = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects|Components|ParticleSystem")
	bool bAutoActivate = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Effects|Components|ParticleSystem")
	EPSCPoolMethod PoolingMethod = EPSCPoolMethod::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Effects|Components|ParticleSystem")
	bool bPreCullCheck = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Effects|Components|ParticleSystem")
	bool bIsPlayerEffect = false;
};

UCLASS(Abstract, MinimalAPI)
class UFXSystemComponent : public UPrimitiveComponent
{
	GENERATED_UCLASS_BODY()
public:

	/**Change a named boolean parameter, ParticleSystemComponent converts to float.*/
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void SetBoolParameter(FName ParameterName, bool Param) {}

	/** Change a named int parameter */
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void SetIntParameter(FName ParameterName, int Param) {}

	/** Change a named float parameter */
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void SetFloatParameter(FName ParameterName, float Param) {}

	/**
	 *	Set a named vector instance parameter on this ParticleSystemComponent.
	 *	Updates the parameter if it already exists, or creates a new entry if not.
	 */
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void SetVectorParameter(FName ParameterName, FVector Param) {}

	/**
	 *	Set a named color instance parameter on this ParticleSystemComponent.
	 *	Updates the parameter if it already exists, or creates a new entry if not.
	 */
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void SetColorParameter(FName ParameterName, FLinearColor Param) {}

	/**
	 *	Set a named actor instance parameter on this ParticleSystemComponent.
	 *	Updates the parameter if it already exists, or creates a new entry if not.
	 */
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void SetActorParameter(FName ParameterName, class AActor* Param) {}

	/**
	 * Get the referenced FXSystem asset.
	*/
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual UFXSystemAsset* GetFXSystemAsset() const { return nullptr; };

	/**
	 *	Enables / disables an emitter by halting spawning of new particles.
	 *  You will still pay the cost of the emitter update.
	 *
	 *	@param	EmitterName			The name of the emitter
	 *	@param	bNewEnableState		The value to set it to
	 */
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void SetEmitterEnable(FName EmitterName, bool bNewEnableState) {};

	/**
	 * Set AutoAttachParent, AutoAttachSocketName, AutoAttachLocationRule, AutoAttachRotationRule, AutoAttachScaleRule to the specified parameters. Does not change bAutoManageAttachment; that must be set separately.
	 * @param  Parent			Component to attach to.
	 * @param  SocketName		Socket on Parent to attach to.
	 * @param  LocationRule		Option for how we handle our location when we attach to Parent.
	 * @param  RotationRule		Option for how we handle our rotation when we attach to Parent.
	 * @param  ScaleRule		Option for how we handle our scale when we attach to Parent.
	 * @see bAutoManageAttachment, AutoAttachParent, AutoAttachSocketName, AutoAttachLocationRule, AutoAttachRotationRule, AutoAttachScaleRule
	 */
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void SetAutoAttachmentParameters(USceneComponent* Parent, FName SocketName, EAttachmentRule LocationRule, EAttachmentRule RotationRule, EAttachmentRule ScaleRule) {}

	/**
	 * Sets whether we should automatically attach to AutoAttachParent when activated, and detach from our parent when completed.
	 * This overrides any current attachment that may be present at the time of activation (deferring initial attachment until activation, if AutoAttachParent is null).
	 * When enabled, detachment occurs regardless of whether AutoAttachParent is assigned, and the relative transform from the time of activation is restored.
	 * This also disables attachment on dedicated servers, where we don't actually activate even if bAutoActivate is true.
	 * @see SetAutoAttachmentParameters()
	 */
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void SetUseAutoManageAttachment(bool bAutoManage) {}

	/**
	 * Deactivates this system and releases it to the pool on completion.
	 * Usage of this PSC reference after this call is unsafe.
	 * You should clear out your references to it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Effects|Components|ParticleSystem")
	virtual void ReleaseToPool() {}

	/** Returns an approximate memory usage value for this component. */
	virtual uint32 GetApproxMemoryUsage() const { return 0; }

	virtual void ActivateSystem(bool bFlagAsJustAttached = false) {};

	/** Forces component to deactivate immediately. */
	virtual void DeactivateImmediate() {}

	/** Information to display on the debug HUD. */
	virtual void GatherDebugHudStats(int32& ActiveEmitters, int32& TotalEmitters, int32& ActiveParticles) const {}

	/** Returns true if we have crossed LWC tiles to the point that we may introduce artifacts. */
	static ENGINE_API bool RequiresLWCTileRecache(const FVector3f CurrentTile, const FVector CurrentLocation);

#if WITH_PER_COMPONENT_PARTICLE_PERF_STATS
	mutable FParticlePerfStats* ParticlePerfStats = nullptr;
#endif

protected:
	ENGINE_API void PrecacheAssetPSOs(UFXSystemAsset* FXSystemAsset);

private:
	/** Helper flag to check if PSOs have been precached already */
	uint8 bPSOPrecacheCalled : 1 = 0;
};
