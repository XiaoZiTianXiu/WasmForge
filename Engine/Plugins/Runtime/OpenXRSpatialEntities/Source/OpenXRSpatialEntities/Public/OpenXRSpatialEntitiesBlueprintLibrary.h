// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "OpenXRSpatialEntitiesTypes.h"
#include "OpenXRSpatialEntitiesBlueprintLibrary.generated.h"

/** BP helpers for FOpenXRSpatialUuid (USTRUCTs cannot host UFUNCTIONs). */
UCLASS()
class OPENXRSPATIALENTITIES_API UOpenXRSpatialEntitiesBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities",
		meta = (DisplayName = "Is Valid (Spatial UUID)", CompactNodeTitle = "VALID"))
	static bool IsValid_SpatialUuid(const FOpenXRSpatialUuid& Uuid);

	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities",
		meta = (DisplayName = "To String (Spatial UUID)", CompactNodeTitle = "->", BlueprintAutocast))
	static FString Conv_SpatialUuidToString(const FOpenXRSpatialUuid& Uuid);

	/** 8-4-4-4-12 hyphenated form. Returns the invalid UUID on parse failure. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities",
		meta = (DisplayName = "Parse Spatial UUID From String"))
	static FOpenXRSpatialUuid ParseSpatialUuid(const FString& InString);

	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities",
		meta = (DisplayName = "Equal (Spatial UUID)", CompactNodeTitle = "==",
			Keywords = "= equal compare"))
	static bool EqualEqual_SpatialUuid(const FOpenXRSpatialUuid& A, const FOpenXRSpatialUuid& B);

	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities",
		meta = (DisplayName = "Not Equal (Spatial UUID)", CompactNodeTitle = "!=",
			Keywords = "!= not equal compare"))
	static bool NotEqual_SpatialUuid(const FOpenXRSpatialUuid& A, const FOpenXRSpatialUuid& B);

	/** Localizable status string for end-user display. Override via project localization tables. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities",
		meta = (DisplayName = "Get Status Message (Persist Result)"))
	static FText Conv_PersistResultToStatusMessage(EOpenXRSpatialPersistResult Result);
};
