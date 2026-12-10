// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "OpenXRSpatialEntitiesTypes.h"
#include "OpenXRSpatialEntitiesSubsystem.generated.h"

class AActor;
class UOpenXRSpatialAnchor;
class USceneComponent;

// One-shot game-thread completion delegates. May fire inline before the
// triggering function returns when preconditions fail (anchor orphaned,
// context not ready, invalid UUID).

DECLARE_DYNAMIC_DELEGATE_TwoParams(FOpenXRSpatialAnchorPersistedDelegate,
	EOpenXRSpatialPersistResult, Result, FOpenXRSpatialUuid, OutUuid);

DECLARE_DYNAMIC_DELEGATE_OneParam(FOpenXRSpatialAnchorUnpersistedDelegate,
	EOpenXRSpatialPersistResult, Result);

DECLARE_DYNAMIC_DELEGATE_TwoParams(FOpenXRSpatialAnchorLoadedDelegate,
	EOpenXRSpatialPersistResult, Result, UOpenXRSpatialAnchor*, OutAnchor);

DECLARE_DYNAMIC_DELEGATE_TwoParams(FOpenXRSpatialAnchorsEnumeratedDelegate,
	EOpenXRSpatialPersistResult, Result, const TArray<FOpenXRSpatialUuid>&, OutUuids);

/**
 * Game-thread, engine-scoped subsystem for the OpenXR Spatial Entities API.
 *
 * Engine-scoped because XrSpatialContextEXT is per-session, not per-world.
 * Sole GC owner of every UOpenXRSpatialAnchor it produces.
 */
UCLASS()
class OPENXRSPATIALENTITIES_API UOpenXRSpatialEntitiesSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	/** Force-loads the module so its IOpenXRExtensionPlugin self-registers before any XR instance. */
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** Tears down every owned anchor so the runtime side cleans up cleanly on engine exit. */
	virtual void Deinitialize() override;

	/** Stable for the lifetime of the OpenXR system; safe to branch on once at startup. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	bool IsSpatialEntitiesSupported() const;

	/** True once xrCreateSpatialContextAsyncEXT has completed; CreateAnchor is rejected before this. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	bool IsReady() const;

	/**
	 * Create an anchor at InWorldTransform (UE world space). Returns nullptr
	 * if !IsReady() or the runtime rejects the call; bOutSuccess mirrors the
	 * outcome for Blueprint branching. Anchor is GC-rooted under this subsystem.
	 */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities", meta = (WorldContext = "WorldContextObject"))
	UOpenXRSpatialAnchor* CreateAnchor(UObject* WorldContextObject, const FTransform& InWorldTransform, bool& bOutSuccess);

	/** Create at RelativeTransform expressed in ReferenceComponent's local space. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities", meta = (WorldContext = "WorldContextObject"))
	UOpenXRSpatialAnchor* CreateAnchorRelativeTo(UObject* WorldContextObject, USceneComponent* ReferenceComponent, const FTransform& RelativeTransform, bool& bOutSuccess);

	/** Create at Hit.ImpactPoint with +Z facing away from Hit.ImpactNormal. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities", meta = (WorldContext = "WorldContextObject"))
	UOpenXRSpatialAnchor* CreateAnchorFromHitResult(UObject* WorldContextObject, const FHitResult& Hit, bool& bOutSuccess);

	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void DestroyAnchor(UOpenXRSpatialAnchor* Anchor);

	/** True once xrCreateSpatialPersistenceContextCompleteEXT has succeeded. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	bool IsPersistenceReady() const;

	/** Currently always false - no sharing extension is wired up yet. Surfaced for forward-compat BP graphs. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	bool IsSharingSupported() const;

	/** Prefer the latent async-action node for new BP graphs. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void PersistAnchor(UOpenXRSpatialAnchor* Anchor, FOpenXRSpatialAnchorPersistedDelegate OnComplete);

	/** Missing UUIDs return UuidNotFound. Prefer the latent async-action node. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void UnpersistAnchor(const FOpenXRSpatialUuid& Uuid, FOpenXRSpatialAnchorUnpersistedDelegate OnComplete);

	/** Loaded anchor is added to the subsystem's owned list before OnComplete fires. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void LoadPersistedAnchor(const FOpenXRSpatialUuid& Uuid, FOpenXRSpatialAnchorLoadedDelegate OnComplete);

	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void EnumeratePersistedAnchors(FOpenXRSpatialAnchorsEnumeratedDelegate OnComplete);

	/**
	 * Call from UAndroidPermissionFunctionLibrary::AcquirePermissions
	 * OnPermissionsGrantedDynamicDelegate. Retries a prior spatial-context
	 * create that failed with PERMISSION_INSUFFICIENT. Safe when no retry
	 * is pending.
	 */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void NotifyPermissionsGranted();

	/** Allocates each call. For hot paths use NativeGetAnchors() from C++. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	TArray<UOpenXRSpatialAnchor*> GetAnchors() const;

	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	UOpenXRSpatialAnchor* GetAnchorByUuid(const FOpenXRSpatialUuid& Uuid) const;

	/** Game-thread only. Do not capture into async tasks - any mutator
	 *  (Create/Destroy/Load/Deinit) on the game thread can reallocate the
	 *  underlying array out from under a captured reference. */
	const TArray<TObjectPtr<UOpenXRSpatialAnchor>>& NativeGetAnchors() const { return Anchors; }

	/** Hook for async-action nodes to share the GC-rooting invariant. Game thread only. */
	void NativeRegisterAnchor(UOpenXRSpatialAnchor* Anchor);

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UOpenXRSpatialAnchor>> Anchors;
};
