// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Provenance/Settings/EUnstorableSensitiveDataHandling.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPath.h"

#include "SensitiveDataSettings.generated.h"

/**
 * How sensitive provenance data is recognised and where it is stored.
 * Use the alias UE::AssetProvenance::FSensitiveDataSettings, except in a UPROPERTY.
 */
USTRUCT()
struct FAssetProvenance_SensitiveDataSettings
{
	GENERATED_BODY()

	/** The registered service that stores sensitive data. When none is set or registered, UnstorableSensitiveData decides what happens. */
	UPROPERTY(EditAnywhere, config, Category = "Sensitive Data")
	FName StorageService;

	/** Treats every prompt as sensitive, independent of whether it was marked by the API. */
	UPROPERTY(EditAnywhere, config, Category = "Sensitive Data")
	bool bTreatPromptsAsSensitive = false;

	/** Custom data of these struct types is treated as sensitive, independent of whether it was marked by the API. */
	UPROPERTY(EditAnywhere, config, Category = "Sensitive Data", meta = (AllowedClasses = "/Script/CoreUObject.ScriptStruct"))
	TArray<FSoftObjectPath> SensitiveCustomDataStructs;

	/** What should be done when no service is configured to store sensitive data. */
	UPROPERTY(EditAnywhere, config, Category = "Sensitive Data")
	EAssetProvenance_UnstorableSensitiveDataHandling UnstorableSensitiveData = EAssetProvenance_UnstorableSensitiveDataHandling::DropWithNotification;

	/** How long signing waits for each request to the storage service before it gives up and fails. */
	UPROPERTY(EditAnywhere, config, Category = "Sensitive Data", meta = (ClampMin = "1", Units = "Seconds"))
	float StorageTimeoutSeconds = 10.f;
};

namespace UE::AssetProvenance
{
using FSensitiveDataSettings = FAssetProvenance_SensitiveDataSettings;
}
