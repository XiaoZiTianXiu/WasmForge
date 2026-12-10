// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"
#include "ValidateSpatialPropertiesCommandlet.generated.h"

#define UE_API UNREALED_API

/**
 * Scans the reflected property system for FVector UPROPERTYs that may be
 * missing meta=(Spatial) for correct LUF coordinate display in the editor.
 *
 * Outputs a full inventory CSV and a color-coded HTML report to Saved/Commandlets/.
 *
 * Switches:
 *   -Verbose                  Log every scanned property
 *
 * Value args:
 *   -ModuleFilter=X           Only scan modules whose name contains X
 *   -SpatialKeywords=A,B,...  Override positive spatial name keywords
 *   -ExcludeKeywords=A,B,...  Override negative exclusion keywords
 *
 * Subclass to add project-specific filtering by overriding ShouldScanStruct/ShouldIncludeProperty.
 */
UCLASS(MinimalAPI)
class UValidateSpatialPropertiesCommandlet : public UCommandlet
{
	GENERATED_UCLASS_BODY()

	UE_API virtual int32 Main(const FString& Params) override;

protected:
	UE_API virtual bool ShouldScanStruct(const UStruct* Struct) const;
	UE_API virtual bool ShouldIncludeProperty(const UStruct* Struct, const FProperty* Property) const;
};

#undef UE_API
