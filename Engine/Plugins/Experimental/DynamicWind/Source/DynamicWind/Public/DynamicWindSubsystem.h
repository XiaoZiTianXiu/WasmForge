// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/SparseArray.h"
#include "DynamicWindLog.h"
#include "DynamicWindParameters.h"
#include "PrimitiveComponentId.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/WeakObjectPtr.h"

#include "DynamicWindSubsystem.generated.h"

class FDynamicWindTransformProvider;
class UDynamicWindData;
class UInstancedSkinnedMeshComponent;
class USkeleton;
class USkinnedAsset;
class UTransformProviderData;

UCLASS(BlueprintType, ClassGroup = (Rendering, Common))
class UDynamicWindSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	DYNAMICWIND_API virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	DYNAMICWIND_API virtual void PostInitialize() override;
	DYNAMICWIND_API virtual void PreDeinitialize() override;

	DYNAMICWIND_API virtual void Tick(float DeltaTime) override;
	DYNAMICWIND_API virtual bool IsTickable() const override;
	DYNAMICWIND_API virtual bool IsTickableInEditor() const override;
	DYNAMICWIND_API virtual TStatId GetStatId() const override;

	static DYNAMICWIND_API bool IsEnabled();

	/** Returns the current value of r.DynamicWind.Force.Enable. */
	static DYNAMICWIND_API bool IsForceSimulationEnabled();

	UFUNCTION(BlueprintCallable, Category = "DynamicWind")
	DYNAMICWIND_API float GetBlendedWindAmplitude() const;

	UFUNCTION(BlueprintCallable, Category = "DynamicWind")
	DYNAMICWIND_API void UpdateWindParameters(const FDynamicWindParameters& Parameters);

	/** Register a radial wind force. Returns a generation-safe handle. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWind|Force")
	DYNAMICWIND_API FDynamicWindForceHandle RegisterForce(const FDynamicWindForceParameters& Params);

	/** Update an existing force. No-op if the handle is stale. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWind|Force")
	DYNAMICWIND_API void UpdateForce(FDynamicWindForceHandle Handle, const FDynamicWindForceParameters& Params);

	/** Appends a temporal event to an existing force. No-op if the handle is stale. */
	DYNAMICWIND_API void EmitTemporalEvent(
		FDynamicWindForceHandle Handle,
		const FDynamicWindTemporalEventParameters& Event);

	/** Release an existing force. No-op if the handle is stale. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWind|Force")
	DYNAMICWIND_API void ReleaseForce(FDynamicWindForceHandle Handle);

	/** Defers release briefly so editor component re-registration can preserve the force history. */
	DYNAMICWIND_API void QueueForceRelease(FDynamicWindForceHandle Handle);

	/** Cancels a queued release if the generation-safe handle is still alive. */
	DYNAMICWIND_API bool CancelForceRelease(FDynamicWindForceHandle Handle);

	/** Register a push capsule. Returns a generation-safe handle. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWind|PushCapsule")
	DYNAMICWIND_API FDynamicWindPushCapsuleHandle RegisterPushCapsule(const FDynamicWindPushCapsuleParameters& Params);

	/** Update an existing push capsule. No-op if the handle is stale. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWind|PushCapsule")
	DYNAMICWIND_API void UpdatePushCapsule(FDynamicWindPushCapsuleHandle Handle, const FDynamicWindPushCapsuleParameters& Params);

	/** Release a push capsule. No-op if the handle is stale. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWind|PushCapsule")
	DYNAMICWIND_API void ReleasePushCapsule(FDynamicWindPushCapsuleHandle Handle);

	/**
	 * Register an external velocity volume for promotion and integration. Each call takes its own slot, so
	 * registering one texture twice samples it twice. The registration is dropped automatically once Owner is
	 * destroyed; pass null to keep it alive until released by handle.
	 */
	UFUNCTION(BlueprintCallable, Category = "DynamicWind|ExternalVolume", meta=(DefaultToSelf="Owner"))
	DYNAMICWIND_API FDynamicWindSimulationVolumeHandle RegisterExternalVolume(
		const FDynamicWindSimulationVolumeParameters& Params, const UObject* Owner);

	/** Update an external velocity volume. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWind|ExternalVolume")
	DYNAMICWIND_API void UpdateExternalVolume(FDynamicWindSimulationVolumeHandle Handle, const FDynamicWindSimulationVolumeParameters& Params);

	/** Release an external velocity volume. */
	UFUNCTION(BlueprintCallable, Category = "DynamicWind|ExternalVolume")
	DYNAMICWIND_API void ReleaseExternalVolume(FDynamicWindSimulationVolumeHandle Handle);

private:
	void CreateTransformProvider(UWorld& World);
	void ReleaseTransformProvider();

	void OnComponentRegistered(UInstancedSkinnedMeshComponent* Component);
	void OnComponentUnregistered(UInstancedSkinnedMeshComponent* Component);
	void OnComponentSetTransformProvider(UInstancedSkinnedMeshComponent* Component, UTransformProviderData* NewProvider);

	bool RemoveForce(FDynamicWindForceHandle Handle);
	void PushForcesToProvider();
	void PushCapsulesToProvider();
	void PushExternalVolumesToProvider();

	void SendAddComponentId(uint32 AssetUniqueId, FPrimitiveComponentId ComponentId);
	void SendRemoveComponentId(uint32 AssetUniqueId, FPrimitiveComponentId ComponentId);

	using FTransformProviderPtr = TSharedPtr<FDynamicWindTransformProvider, ESPMode::ThreadSafe>;

	FTransformProviderPtr TransformProvider;

	/** Per-component memory of which asset id it was registered against, so we can
	 *  unregister cleanly after the component's transform provider or skinned asset has
	 *  already changed. Game-thread only. */
	TMap<TWeakObjectPtr<UInstancedSkinnedMeshComponent>, uint32> ComponentToAssetId;

	template <typename TParameters>
	struct TCoverageSlot
	{
		TParameters Data;
		uint32 Generation = 0;
	};

	struct FForceSlot
	{
		FDynamicWindForceParameters Data;
		uint32 Generation = 0;
	};

	TSparseArray<FForceSlot> Forces;
	TMap<FDynamicWindForceHandle, double> PendingForceReleases;
	TSparseArray<TCoverageSlot<FDynamicWindPushCapsuleParameters>> PushCapsules;

	using FPushCapsuleSlot = TCoverageSlot<FDynamicWindPushCapsuleParameters>;

	struct FExternalVolumeSlot
	{
		FDynamicWindSimulationVolumeParameters Data;
		FMatrix44f VolumeUVToWorld = FMatrix44f::Identity;
		FMatrix44f WorldToVolumeUV = FMatrix44f::Identity;
		uint32 Generation = 0;

		/**
		 * Scopes the registration to a holder's lifetime. Explicitly null means the slot is released only by
		 * an explicit handle call; otherwise the slot is dropped once the holder is gone.
		 */
		TWeakObjectPtr<const UObject> Owner;
	};

	TSparseArray<FExternalVolumeSlot> ExternalVolumes;

	uint32 NextSlotGeneration = 1;

	/** Drops slots whose owner has been destroyed. */
	void SweepStaleExternalVolumes();

	/** Assigns a slot's parameters, resolving its transforms and updating what keeps its texture alive. */
	void SetExternalVolumeSlotData(FExternalVolumeSlot& Slot, const FDynamicWindSimulationVolumeParameters& Params);
	void ReleaseExternalVolumeSlotData(FExternalVolumeSlot& Slot);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextureRenderTargetVolume>> ReferencedVolumeTextures;

	FDelegateHandle OnPostGarbageCollectHandle;
	FDelegateHandle OnRegisteredHandle;
	FDelegateHandle OnUnregisteredHandle;
	FDelegateHandle OnTransformProviderChangedHandle;

#if WITH_EDITORONLY_DATA
	FDelegateHandle OnPreRecreateScene;
	FDelegateHandle OnPostRecreateScene;
#endif
};
