// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "OpenXRSpatialEntitiesTypes.h"
#include "OpenXRSpatialAnchor.generated.h"

class FOpenXRSpatialEntities;

/**
 * Per-frame pose broadcast for a tracked anchor. Game thread.
 *
 * Fires every UpdateDeviceLocations tick while TrackingState is Tracking
 * or Paused, even when the pose did not change. Debounce or compare in
 * expensive listeners. WorldTransform equals GetCurrentWorldTransform()
 * at broadcast time.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOpenXRSpatialAnchorPoseUpdatedDelegate,
	FTransform, WorldTransform, EOpenXRSpatialAnchorTrackingState, NewState);

/**
 * Edge-triggered tracking-state transition broadcast. Game thread.
 *
 * Per-frame transitions fire immediately AFTER OnPoseUpdated for the same
 * frame. The orphan path (DestroyAnchor / session teardown) fires this
 * delegate WITHOUT a preceding OnPoseUpdated - capture the last OnPoseUpdated
 * transform beforehand if a "final pose" is needed.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOpenXRSpatialAnchorTrackingStateChangedDelegate,
	EOpenXRSpatialAnchorTrackingState, OldState, EOpenXRSpatialAnchorTrackingState, NewState);

/**
 * UObject wrapper around a single XR_EXT_spatial_anchor entity.
 *
 * Created by UOpenXRSpatialEntitiesSubsystem::CreateAnchor, kept alive by
 * the subsystem, and "orphaned" (IsValidAnchor() false) when the runtime
 * entity is destroyed - explicitly or via session teardown.
 *
 * The opaque XrSpatialEntityEXT handle is intentionally kept off the public
 * surface; add a native-only friend accessor rather than leaking it.
 */
UCLASS(BlueprintType, meta = (Category = "OpenXR|Spatial Entities"))
class OPENXRSPATIALENTITIES_API UOpenXRSpatialAnchor : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * True while the underlying OpenXR entity handle is alive. Pause and
	 * stop transitions are reflected in GetTrackingState() - an anchor
	 * can be "valid" but not currently tracked (its cached pose may be
	 * stale). Returns false after the entity has been destroyed by either
	 * DestroyAnchor or session teardown.
	 */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	bool IsValidAnchor() const;

	/**
	 * Latest pose returned by the runtime, in tracking space (no world
	 * conversion applied). Most callers want GetCurrentWorldTransform instead.
	 */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	FTransform GetCurrentTrackingSpaceTransform() const { return CurrentTrackingTransform; }

	/**
	 * Tracking-space pose composed with the engine's current
	 * tracking-to-world transform. Falls back to the raw tracking-space
	 * value when no XR tracking system is active.
	 */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	FTransform GetCurrentWorldTransform() const;

	/** Latest tracking state reported by the runtime for this anchor. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	EOpenXRSpatialAnchorTrackingState GetTrackingState() const { return TrackingState; }

	/**
	 * The UUID this anchor is associated with in the persistence store.
	 *
	 * Populated automatically when:
	 *   - PersistAnchor succeeds (UUID returned by the runtime).
	 *   - LoadPersistedAnchor succeeds (UUID supplied by the caller).
	 *
	 * Cleared automatically when:
	 *   - UnpersistAnchor succeeds (the UUID is no longer in the store).
	 *
	 * Returns the default-invalid UUID (`IsValid` == false) when this
	 * anchor has never been persisted.
	 *
	 * The cached UUID survives orphaning and explicit destroy: the
	 * persistence-store entry outlives the in-session entity handle, so
	 * holding the UUID lets callers reload the anchor in a later session.
	 */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	FOpenXRSpatialUuid GetPersistedUuid() const { return PersistedUuid; }

	/** True when GetPersistedUuid would return a valid UUID. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	bool IsPersisted() const { return PersistedUuid.IsValid(); }

	/**
	 * Destroy this anchor's underlying OpenXR entity and drop it from the
	 * subsystem's list. Equivalent to UOpenXRSpatialEntitiesSubsystem::DestroyAnchor(this);
	 * exposed as an instance method for Blueprint convenience.
	 */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void DestroyAnchor();

	/** See FOpenXRSpatialAnchorPoseUpdatedDelegate. */
	UPROPERTY(BlueprintAssignable, Category = "OpenXR|Spatial Entities")
	FOpenXRSpatialAnchorPoseUpdatedDelegate OnPoseUpdated;

	/** See FOpenXRSpatialAnchorTrackingStateChangedDelegate. */
	UPROPERTY(BlueprintAssignable, Category = "OpenXR|Spatial Entities")
	FOpenXRSpatialAnchorTrackingStateChangedDelegate OnTrackingStateChanged;

private:
	friend class FOpenXRSpatialEntities;

	/** Called once after NewObject<> before the anchor is published. Game thread only. */
	void NativeInitialize(uint64 InEntityHandleAsAtom, uint64 InEntityIdAsAtom);

	/**
	 * Writes a snapshot result and always broadcasts OnPoseUpdated;
	 * broadcasts OnTrackingStateChanged only on state transition.
	 * Game thread only.
	 */
	void NativeUpdatePose(const FTransform& InTrackingSpaceTransform, EOpenXRSpatialAnchorTrackingState InState);

	/**
	 * Zero the cached handle/id. Must run BEFORE the underlying
	 * XrSpatialEntityEXT handle is destroyed. Game thread only.
	 */
	void NativeOrphan();

	void NativeSetPersistedUuid(const FOpenXRSpatialUuid& InUuid) { PersistedUuid = InUuid; }
	void NativeClearPersistedUuid() { PersistedUuid = FOpenXRSpatialUuid{}; }
	uint64 NativeGetEntityHandleAsAtom() const { return EntityHandleAsAtom; }
	uint64 NativeGetEntityId() const { return EntityIdAsAtom; }

	/**
	 * Stored as uint64 so this public header does not need to include the
	 * OpenXR headers; XR_DEFINE_HANDLE is 64-bit on every supported platform.
	 */
	uint64 EntityHandleAsAtom = 0;
	uint64 EntityIdAsAtom = 0;

	/**
	 * Tracking-space (not world-space) so each GetCurrentWorldTransform
	 * call picks up the live IXRTrackingSystem::GetTrackingToWorldTransform.
	 */
	UPROPERTY(Transient)
	FTransform CurrentTrackingTransform = FTransform::Identity;

	UPROPERTY(Transient)
	EOpenXRSpatialAnchorTrackingState TrackingState = EOpenXRSpatialAnchorTrackingState::Unknown;

	/** Survives orphan/destroy so callers can reload the anchor in a future session. */
	UPROPERTY(Transient)
	FOpenXRSpatialUuid PersistedUuid;

	/** Diagnostic one-shot, set after the first NativeUpdatePose log fires. Never reset. */
	bool bHasLoggedFirstUpdate = false;

	/** Diagnostic one-shot, set after the first UpdateAnchorPoses snapshot for this anchor. Never reset. */
	bool bHasLoggedFirstSnapshot = false;
};
