// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "Settings/ContextSettingsC2PA.h"
#include "ProvenanceSettingsGlobalC2PA.generated.h"

/**
 * The C2PA settings that belong to the project rather than to the user on this machine.
 * Credentials, which are per machine, live on UProvenanceSettingsPerUserC2PA instead.
 */
UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "Provenance C2PA"))
class PROVENANCEC2PA_API UProvenanceSettingsGlobalC2PA : public UDeveloperSettings
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, config, Category = "Context")
	FProvenanceC2PA_ContextSettings ContextSettings;
};
