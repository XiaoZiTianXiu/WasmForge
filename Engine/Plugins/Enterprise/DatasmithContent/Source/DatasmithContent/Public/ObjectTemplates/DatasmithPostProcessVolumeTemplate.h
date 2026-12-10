// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ObjectTemplates/DatasmithCineCameraComponentTemplate.h"
#include "ObjectTemplates/DatasmithObjectTemplate.h"

#include "DatasmithPostProcessVolumeTemplate.generated.h"

#define UE_API DATASMITHCONTENT_API

/**
 * Represents an APostProcessVolume
 */
UCLASS(MinimalAPI)
class UDatasmithPostProcessVolumeTemplate : public UDatasmithObjectTemplate
{
	GENERATED_BODY()

public:
	UDatasmithPostProcessVolumeTemplate()
		: UDatasmithObjectTemplate(true)
	{}

	UPROPERTY()
	FDatasmithPostProcessSettingsTemplate Settings;

	UPROPERTY()
	uint32 bEnabled:1;

	UPROPERTY()
	uint32 bUnbound:1;

	UE_API virtual UObject* UpdateObject( UObject* Destination, bool bForce = false ) override;
	UE_API virtual void Load( const UObject* Source ) override;
	UE_API virtual bool Equals( const UDatasmithObjectTemplate* Other ) const override;
};

#undef UE_API
