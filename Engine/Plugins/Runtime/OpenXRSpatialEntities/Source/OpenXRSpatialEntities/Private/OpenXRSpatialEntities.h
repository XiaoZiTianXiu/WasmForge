// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IOpenXRExtensionPlugin.h"
#include "UObject/WeakObjectPtr.h"
#include "Templates/Function.h"
#include "OpenXRSpatialEntitiesExt.h"
#include "OpenXRSpatialEntitiesFutures.h"

class UOpenXRSpatialAnchor;
struct FOpenXRSpatialUuid;
enum class EOpenXRSpatialPersistResult : uint8;

/**
 * Extension-plugin object for the OpenXR Spatial Entities family. Owned by
 * FOpenXRSpatialEntitiesModule, registered with IOpenXRExtensionPlugin in
 * the constructor, and discovered by OpenXRHMD during instance creation.
 */
class FOpenXRSpatialEntities : public IOpenXRExtensionPlugin
{
public:
	FOpenXRSpatialEntities();
	virtual ~FOpenXRSpatialEntities();

	// IOpenXRExtensionPlugin
	virtual FString GetDisplayName() override
	{
		return FString(TEXT("OpenXRSpatialEntities"));
	}

	virtual bool GetRequiredExtensions(TArray<const ANSICHAR*>& OutExtensions) override;
	virtual void PostCreateInstance(XrInstance InInstance) override;
	virtual void PostGetSystem(XrInstance InInstance, XrSystemId InSystem) override;
	virtual void PostCreateSession(XrSession InSession) override;
	virtual void OnDestroySession(XrSession InSession) override;
	virtual void UpdateDeviceLocations(XrSession InSession, XrTime DisplayTime, XrSpace TrackingSpace) override;
	virtual void OnEvent(XrSession InSession, const XrEventDataBaseHeader* InHeader) override;

	/** True only after PostCreateInstance succeeded in resolving all required PFNs. */
	bool IsAvailable() const { return bIsAvailable; }

	/** True only after the runtime advertised XR_SPATIAL_CAPABILITY_ANCHOR_EXT for the system. */
	bool IsSupported() const { return bIsSupported; }

	/** Future pump used to drive XR_EXT_future async operations. Game-thread only. */
	FOpenXRSpatialFuturePump& GetFuturePump() { return FuturePump; }

	/** True once xrCreateSpatialContextAsyncEXT has completed and we hold a live spatial context. */
	bool IsContextReady() const { return SpatialContext != XR_NULL_HANDLE; }

	/** Synchronously create a spatial-anchor entity. Returns nullptr if preconditions are not met. */
	UOpenXRSpatialAnchor* CreateAnchor(UObject* Outer, const FTransform& InWorldTransform);

	void DestroyAnchor(UOpenXRSpatialAnchor* Anchor);

	bool IsPersistenceContextReady() const { return PersistenceContext != XR_NULL_HANDLE; }

	using FPersistAnchorCallback = TUniqueFunction<void(EOpenXRSpatialPersistResult, const FOpenXRSpatialUuid&)>;
	using FUnpersistAnchorCallback = TUniqueFunction<void(EOpenXRSpatialPersistResult)>;

	void PersistAnchor(UOpenXRSpatialAnchor* Anchor, FPersistAnchorCallback OnComplete);
	void UnpersistAnchor(const FOpenXRSpatialUuid& Uuid, FUnpersistAnchorCallback OnComplete);

	using FLoadAnchorCallback = TUniqueFunction<void(EOpenXRSpatialPersistResult, UOpenXRSpatialAnchor*)>;
	using FEnumerateAnchorsCallback = TUniqueFunction<void(EOpenXRSpatialPersistResult, const TArray<FOpenXRSpatialUuid>&)>;

	/**
	 * Discover and materialize the persisted anchor identified by Uuid.
	 * Outer is held weakly so an editor reload / PIE end before completion
	 * downgrades to GetTransientPackage rather than failing the callback.
	 */
	void LoadPersistedAnchor(UObject* Outer, const FOpenXRSpatialUuid& Uuid, FLoadAnchorCallback OnComplete);

	void EnumeratePersistedAnchors(FEnumerateAnchorsCallback OnComplete);

	/** Retry BeginCreateSpatialContext if a prior create returned XR_ERROR_PERMISSION_INSUFFICIENT. */
	void NotifyPermissionsGranted();

private:
	/**
	 * Resolves every PFN in ENUM_XR_SPATIAL_ENTITIES_ENTRYPOINTS into the
	 * OpenXRSpatialEntitiesDynamicAPI namespace. Returns true iff all
	 * required entry points were found. bIsAvailable is gated on this so
	 * call sites can dispatch without per-PFN null checks.
	 */
	bool ResolveExtFunctions(XrInstance InInstance);

	void EnumerateAndGateCapabilities(XrInstance InInstance, XrSystemId InSystem);
	void BeginCreateSpatialContext();
	void BeginCreatePersistenceContext();
	void UpdateAnchorPoses(XrTime DisplayTime, XrSpace TrackingSpace);

	XrInstance                     Instance           = XR_NULL_HANDLE;
	XrSystemId                     SystemId           = XR_NULL_SYSTEM_ID;
	XrSession                      Session            = XR_NULL_HANDLE;
	XrSpatialContextEXT            SpatialContext     = XR_NULL_HANDLE;
	XrSpatialPersistenceContextEXT PersistenceContext = XR_NULL_HANDLE;

	/** Most recent (TrackingSpace, DisplayTime); CreateAnchor reads these the same frame. */
	XrSpace LastTrackingSpace = XR_NULL_HANDLE;
	XrTime  LastDisplayTime   = 0;

	FOpenXRSpatialFuturePump FuturePump;

	/**
	 * Weak refs only - the subsystem owns the strong UPROPERTY refs.
	 * Stale entries are pruned during the per-frame walk.
	 */
	TArray<TWeakObjectPtr<UOpenXRSpatialAnchor>> TrackedAnchors;

	bool bIsAvailable = false;
	bool bIsSupported = false;

	/**
	 * True once BeginCreatePersistenceContext has been issued for the
	 * current session, so the deferred-bootstrap retry is self-idempotent.
	 * Cleared in OnDestroySession.
	 */
	bool bPersistenceContextRequested = false;

	/**
	 * Set when xrCreateSpatialContextCompleteEXT returned
	 * XR_ERROR_PERMISSION_INSUFFICIENT. NotifyPermissionsGranted retries
	 * once and clears. Cleared in OnDestroySession.
	 */
	bool bSpatialContextDeferredOnPermission = false;
};
