// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Guid.h"
#include "OpenXRSpatialEntitiesTypes.generated.h"

/** Values map 1:1 to XrSpatialEntityTrackingStateEXT - safe to static_cast from the runtime value. */
UENUM(BlueprintType)
enum class EOpenXRSpatialAnchorTrackingState : uint8
{
	Unknown		UMETA(DisplayName = "Unknown"),
	Stopped		UMETA(DisplayName = "Stopped"),
	Paused		UMETA(DisplayName = "Paused"),
	Tracking	UMETA(DisplayName = "Tracking"),
};

/**
 * XrSpatialPersistenceContextResultEXT + common XrResult failure codes.
 * Append-only: existing entries keep their integer values so saved BP
 * assets stay compatible.
 *
 * UOpenXRSpatialEntitiesBlueprintLibrary::Conv_PersistResultToStatusMessage
 * produces a localized status string.
 */
UENUM(BlueprintType)
enum class EOpenXRSpatialPersistResult : uint8
{
	Success					UMETA(DisplayName = "Success"),
	Failed					UMETA(DisplayName = "Failed"),
	EntityNotTracking		UMETA(DisplayName = "Entity Not Tracking"),
	UuidNotFound			UMETA(DisplayName = "UUID Not Found"),
	PermissionInsufficient	UMETA(DisplayName = "Permission Insufficient"),
	RuntimeFailure			UMETA(DisplayName = "Runtime Failure"),
	LimitReached			UMETA(DisplayName = "Limit Reached"),
	SessionLost				UMETA(DisplayName = "Session Lost"),
	OutOfMemory				UMETA(DisplayName = "Out Of Memory"),
};

/**
 * BP wrapper around XrUuidEXT. FGuid-backed for cheap hash/compare; the
 * runtime treats UUIDs as opaque 16-byte blobs so the byte-wise round-trip
 * is lossless regardless of endianness.
 */
USTRUCT(BlueprintType)
struct OPENXRSPATIALENTITIES_API FOpenXRSpatialUuid
{
	GENERATED_BODY()

	/** Read-only in editor; construct via Parse Spatial UUID From String or GetPersistedUuid. */
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "OpenXR|Spatial Entities")
	FGuid Guid;

	FORCEINLINE bool IsValid() const
	{
		return Guid.IsValid();
	}

	FORCEINLINE bool operator==(const FOpenXRSpatialUuid& Other) const { return Guid == Other.Guid; }
	FORCEINLINE bool operator!=(const FOpenXRSpatialUuid& Other) const { return Guid != Other.Guid; }
};

FORCEINLINE uint32 GetTypeHash(const FOpenXRSpatialUuid& Uuid)
{
	return GetTypeHash(Uuid.Guid);
}
