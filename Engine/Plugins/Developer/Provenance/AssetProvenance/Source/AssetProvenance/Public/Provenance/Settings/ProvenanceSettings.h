// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "Provenance/Settings/EngineIdentitySettings.h"
#include "Provenance/Settings/ProvenanceThumbnailSettings.h"
#include "Provenance/Settings/SensitiveDataSettings.h"

#include "ProvenanceSettings.generated.h"

/**
 * The provenance settings that belong to the project rather than to the user on this machine.
 *
 * Project rather than per-user because what is here changes the content of a signed manifest, which every machine
 * working on the project has to agree on. Credentials, which are per machine, live on the standard's own settings
 * object instead.
 */
// Exported because the standards read it: a UCLASS without an API macro gets NO_API on StaticClass, which GetDefault needs.
UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "Provenance"))
class ASSETPROVENANCE_API UProvenanceSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, config, Category = "Engine Identity")
	FEngineIdentitySettings EngineIdentity;

	UPROPERTY(EditAnywhere, config, Category = "Thumbnails")
	FProvenanceThumbnailSettings Thumbnails;

	/** Which provenance data is sensitive, and where it is stored instead of being published in a manifest. */
	UPROPERTY(EditAnywhere, config, Category = "Sensitive Data")
	FAssetProvenance_SensitiveDataSettings SensitiveData;
};
