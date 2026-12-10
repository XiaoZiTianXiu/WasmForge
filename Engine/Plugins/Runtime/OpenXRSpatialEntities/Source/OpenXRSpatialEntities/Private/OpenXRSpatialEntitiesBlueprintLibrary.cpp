// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRSpatialEntitiesBlueprintLibrary.h"

#define LOCTEXT_NAMESPACE "OpenXRSpatialEntities"

bool UOpenXRSpatialEntitiesBlueprintLibrary::IsValid_SpatialUuid(const FOpenXRSpatialUuid& Uuid)
{
	return Uuid.IsValid();
}

FString UOpenXRSpatialEntitiesBlueprintLibrary::Conv_SpatialUuidToString(const FOpenXRSpatialUuid& Uuid)
{
	return Uuid.Guid.ToString(EGuidFormats::DigitsWithHyphens);
}

FOpenXRSpatialUuid UOpenXRSpatialEntitiesBlueprintLibrary::ParseSpatialUuid(const FString& InString)
{
	// FGuid::Parse leaves Out.Guid zeroed on failure, giving callers the invalid UUID.
	FOpenXRSpatialUuid Out;
	FGuid::Parse(InString, Out.Guid);
	return Out;
}

bool UOpenXRSpatialEntitiesBlueprintLibrary::EqualEqual_SpatialUuid(const FOpenXRSpatialUuid& A, const FOpenXRSpatialUuid& B)
{
	return A == B;
}

bool UOpenXRSpatialEntitiesBlueprintLibrary::NotEqual_SpatialUuid(const FOpenXRSpatialUuid& A, const FOpenXRSpatialUuid& B)
{
	return A != B;
}

FText UOpenXRSpatialEntitiesBlueprintLibrary::Conv_PersistResultToStatusMessage(EOpenXRSpatialPersistResult Result)
{
	switch (Result)
	{
		case EOpenXRSpatialPersistResult::Success:
			return LOCTEXT("PersistResult_Success",
				"Saved successfully.");

		case EOpenXRSpatialPersistResult::EntityNotTracking:
			return LOCTEXT("PersistResult_EntityNotTracking",
				"Tracking is still establishing for this spot. Look around the space for a few seconds and try again.");

		case EOpenXRSpatialPersistResult::UuidNotFound:
			return LOCTEXT("PersistResult_UuidNotFound",
				"That saved location is no longer available.");

		case EOpenXRSpatialPersistResult::PermissionInsufficient:
			return LOCTEXT("PersistResult_PermissionInsufficient",
				"Spatial-anchor permission is required. Please enable it in your device settings and try again.");

		case EOpenXRSpatialPersistResult::RuntimeFailure:
			return LOCTEXT("PersistResult_RuntimeFailure",
				"The XR runtime reported a problem. Please try again.");

		case EOpenXRSpatialPersistResult::LimitReached:
			return LOCTEXT("PersistResult_LimitReached",
				"You have reached the maximum number of saved spatial anchors. Remove some before adding new ones.");

		case EOpenXRSpatialPersistResult::SessionLost:
			return LOCTEXT("PersistResult_SessionLost",
				"The XR session was interrupted. Please put the headset back on or restart the app.");

		case EOpenXRSpatialPersistResult::OutOfMemory:
			return LOCTEXT("PersistResult_OutOfMemory",
				"The device is low on memory. Close other apps and try again.");

		case EOpenXRSpatialPersistResult::Failed:
		default:
			return LOCTEXT("PersistResult_Failed",
				"Could not complete the operation. Please try again.");
	}
}

#undef LOCTEXT_NAMESPACE
