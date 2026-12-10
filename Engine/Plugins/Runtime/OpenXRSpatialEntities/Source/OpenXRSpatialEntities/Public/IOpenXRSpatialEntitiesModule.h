// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Templates/Function.h"

class UOpenXRSpatialAnchor;
struct FOpenXRSpatialUuid;
enum class EOpenXRSpatialPersistResult : uint8;

/**
 * Public module interface for the OpenXR Spatial Entities plugin.
 *
 * Gameplay code should normally use UOpenXRSpatialEntitiesSubsystem; this
 * interface exists for the subsystem and other native consumers.
 */
class IOpenXRSpatialEntitiesModule : public IModuleInterface
{
public:
	static inline IOpenXRSpatialEntitiesModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IOpenXRSpatialEntitiesModule>("OpenXRSpatialEntities");
	}

	/** Cheaper than Get() in cold paths - avoids forcing a module load. */
	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded("OpenXRSpatialEntities");
	}

	/** Plugin loaded AND runtime advertised required extensions AND capability gate passed. */
	virtual bool IsSpatialEntitiesSupported() const = 0;

	/** True once xrCreateSpatialContextAsyncEXT has completed; CreateAnchor returns nullptr before this. */
	virtual bool IsContextReady() const = 0;

	virtual UOpenXRSpatialAnchor* CreateAnchor(UObject* Outer, const FTransform& InWorldTransform) = 0;
	virtual void DestroyAnchor(UOpenXRSpatialAnchor* Anchor) = 0;

	/** True once xrCreateSpatialPersistenceContextCompleteEXT has succeeded. */
	virtual bool IsPersistenceContextReady() const = 0;

	using FPersistAnchorCallback = TUniqueFunction<void(EOpenXRSpatialPersistResult Result, const FOpenXRSpatialUuid& OutUuid)>;
	using FUnpersistAnchorCallback = TUniqueFunction<void(EOpenXRSpatialPersistResult Result)>;

	/** Callback fires on the game thread; synchronously Failed if preconditions are not met. */
	virtual void PersistAnchor(UOpenXRSpatialAnchor* Anchor, FPersistAnchorCallback OnComplete) = 0;

	/** Missing UUIDs return UuidNotFound. */
	virtual void UnpersistAnchor(const FOpenXRSpatialUuid& Uuid, FUnpersistAnchorCallback OnComplete) = 0;

	using FLoadAnchorCallback = TUniqueFunction<void(EOpenXRSpatialPersistResult Result, UOpenXRSpatialAnchor* OutAnchor)>;
	using FEnumerateAnchorsCallback = TUniqueFunction<void(EOpenXRSpatialPersistResult Result, const TArray<FOpenXRSpatialUuid>& OutUuids)>;

	virtual void LoadPersistedAnchor(UObject* Outer, const FOpenXRSpatialUuid& Uuid, FLoadAnchorCallback OnComplete) = 0;
	virtual void EnumeratePersistedAnchors(FEnumerateAnchorsCallback OnComplete) = 0;

	/** Retry BeginCreateSpatialContext if a prior create returned XR_ERROR_PERMISSION_INSUFFICIENT. */
	virtual void NotifyPermissionsGranted() = 0;
};
