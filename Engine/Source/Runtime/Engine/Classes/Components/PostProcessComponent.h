// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ScriptInterface.h"
#include "Components/SceneComponent.h"
#include "Engine/BlendableInterface.h"
#include "Engine/Scene.h"
#include "Components/ShapeComponent.h"
#include "Interfaces/Interface_PostProcessVolume.h"
#include "PostProcessComponent.generated.h"

struct FVolumeBoundsMesh;

/**
 *  PostProcessComponent. Enables Post process controls for blueprints.
 *	Will use a parent UShapeComponent or VolumeBoundsMesh to provide volume data if available.
 */

UCLASS(ClassGroup = Rendering, collapsecategories, hidecategories = (Object), editinlinenew, meta = (BlueprintSpawnableComponent), MinimalAPI)
class UPostProcessComponent : public USceneComponent, public IInterface_PostProcessVolume
{
	GENERATED_UCLASS_BODY()

	/** Post process settings to use for this volume. */
	UPROPERTY(interp, Category = PostProcessVolume, meta = (ShowOnlyInnerProperties))
	struct FPostProcessSettings Settings;

	/**
	 * Priority of this volume. In the case of overlapping volumes the one with the highest priority
	 * overrides the lower priority ones. The order is undefined if two or more overlapping volumes have the same priority.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = PostProcessVolume)
	float Priority;

	/** World space radius around the volume that is used for blending (only if not unbound).			*/
	UPROPERTY(interp, Category = PostProcessVolume, meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "6000.0"))
	float BlendRadius;

	/** 0:no effect, 1:full effect */
	UPROPERTY(interp, Category = PostProcessVolume, BlueprintReadWrite, meta = (UIMin = "0.0", UIMax = "1.0"))
	float BlendWeight;

	/** Whether this volume is enabled or not.															*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = PostProcessVolume)
	uint32 bEnabled: 1;

	/** set this to false to use the parent shape component or VolumeBoundsMesh as volume bounds. True affects the whole world regardless.		*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = PostProcessVolume)
	uint32 bUnbound: 1;

	/**
	If true, this volume's post processing is only applied to views owned by this component's owner (or its net owner chain).
	Mirrors UPrimitiveComponent::bOnlyOwnerSee. Only takes effect for game views.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = PostProcessVolume, AdvancedDisplay)
	uint32 bOnlyOwnerSee: 1;

	/**
	If true, this volume's post processing is NOT applied to views owned by this component's owner (or its net owner chain).
	Mirrors UPrimitiveComponent::bOwnerNoSee. Only takes effect for game views.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = PostProcessVolume, AdvancedDisplay)
	uint32 bOwnerNoSee: 1;

	/** Automatically generated GUID for this post process volume, used for deterministic sorting of equal priority volumes. */
	UPROPERTY(TextExportTransient, NonPIEDuplicateTransient, NonTransactional)
	FGuid VolumeGuid;

	// If set, this mesh will be used as bounds for the volume. 
	TPimplPtr<FVolumeBoundsMesh> VolumeBoundsMesh;
	
	TOptional<FBoxSphereBounds> GetPostProcessBounds() const;

	//~ Begin IInterface_PostProcessVolume Interface
	ENGINE_API virtual bool EncompassesPoint(FVector Point, float SphereRadius/*=0.f*/, float* OutDistanceToPoint) override;
	ENGINE_API virtual bool IsRelevantForView(const FSceneView* View) const override;
	virtual FPostProcessVolumeProperties GetProperties() const override
	{
		TOptional<FBoxSphereBounds> PPBounds = GetPostProcessBounds();

		FPostProcessVolumeProperties Ret;
		Ret.bIsEnabled = bEnabled != 0 && ShouldRender();
		Ret.bIsUnbound = bUnbound != 0 || !PPBounds.IsSet();
		Ret.BlendRadius = BlendRadius;
		Ret.BlendWeight = BlendWeight;
		Ret.Priority = Priority;
		Ret.Settings = &Settings;
		Ret.Size = PPBounds.IsSet() ? PPBounds->GetBox().GetVolume() : DBL_MAX;
		Ret.VolumeGuid = VolumeGuid;
		return Ret;
	}
#if DEBUG_POST_PROCESS_VOLUME_ENABLE
	virtual FString GetDebugName() const override
	{
		return GetName();
	}
#endif
	//~ End IInterface_PostProcessVolume Interface

	/** Adds an Blendable (implements IBlendableInterface) to the array of Blendables (if it doesn't exist) and update the weight */
	UFUNCTION(BlueprintCallable, Category="Rendering")
	void AddOrUpdateBlendable(TScriptInterface<IBlendableInterface> InBlendableObject, float InWeight = 1.0f) { Settings.AddBlendable(InBlendableObject, InWeight); }

	/** Sets whether this volume's post processing is only applied to views owned by this component's owner. */
	UFUNCTION(BlueprintCallable, Category="Rendering")
	void SetOnlyOwnerSee(bool bNewOnlyOwnerSee) { bOnlyOwnerSee = bNewOnlyOwnerSee; }

	/** Sets whether this volume's post processing should be hidden from views owned by this component's owner. */
	UFUNCTION(BlueprintCallable, Category="Rendering")
	void SetOwnerNoSee(bool bNewOwnerNoSee) { bOwnerNoSee = bNewOwnerNoSee; }

protected:

	virtual void OnRegister() override;
	virtual void OnUnregister() override;

	//~ Begin UObject Interface
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostInitProperties() override;
	//~ End UObject Interface
};



