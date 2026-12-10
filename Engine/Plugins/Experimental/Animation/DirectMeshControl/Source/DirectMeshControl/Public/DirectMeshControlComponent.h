// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/SkeletalMeshComponent.h"
#include "Misc/Optional.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "DirectMeshControlComponent.generated.h"

#define UE_API DIRECTMESHCONTROL_API

/**
 * UDirectMeshControlComponent is a transient skeletal mesh component that bypasses normal bone transform processing and applies mesh deformers directly.
 * Used by the DMC tools to render per-polygroup visualization sub-meshes.
 * Bone transforms are skipped so that the deformer drives the geometry entirely, enabling the per-polygroup overlay without interfering with the source skeleton.
 */
UCLASS(transient)
class UE_API UDirectMeshControlComponent : public USkeletalMeshComponent
{
	GENERATED_BODY()

public:
	/** UPrimitiveComponent override. Creates a proxy that suppresses the editor selection outline for the DMC visualization meshes. */
	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;

	/** UActorComponent override. Keeps the bounds in sync with the source mesh as it animates, and falls back when the source is destroyed. */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * Sets the skinned mesh the deformer reads from. The geometry is rendered where the source mesh is, regardless of this
	 * component's transform, so the source bounds are used for culling.
	 */
	void SetSourceComponent(USkinnedMeshComponent* InSourceComponent);

protected:
	/**
	 * USceneComponent override. Returns the source component bounds expressed in the LocalToWorld space when available, since the deformed
	 * geometry is a subset of the source mesh. Without a source, returns inflated sub mesh bounds.
	 */
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;

	/** UPrimitiveComponent override. */
	virtual void SendRenderDynamicData_Concurrent() override;

private:
	TWeakObjectPtr<USkinnedMeshComponent> SourceComponent;

	/** Source bounds copied on the game thread, since CalcBounds can run concurrently with the source's own bounds update. */
	TOptional<FBoxSphereBounds> SourceBounds;
};

#undef UE_API
