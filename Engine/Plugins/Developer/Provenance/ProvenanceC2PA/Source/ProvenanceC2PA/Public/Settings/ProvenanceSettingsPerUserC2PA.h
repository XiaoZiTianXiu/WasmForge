// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "Settings/SigningSettingsC2PA.h"
#include "Settings/TrustSettingsC2PA.h"
#include "ProvenanceSettingsPerUserC2PA.generated.h"

/**
 * The C2PA settings that belong to user on the machine rather than to the project.
 *
 * Public because it is what a user edits in Editor Preferences, so anything driving provenance without a person at
 * the keyboard - an automated test, a build step - has to be able to say what to sign with.
 */
UCLASS(config = EditorPerProjectUserSettings, meta = (DisplayName = "Provenance C2PA"))
class PROVENANCEC2PA_API UProvenanceSettingsPerUserC2PA : public UDeveloperSettings
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere, config, Category = "Signing")
	FSigningSettingsC2PA SigningSettings;

	UPROPERTY(EditAnywhere, config, Category = "Trust")
	FProvenanceC2PA_TrustSettings TrustSettings;

	/**
	 * Where signing credentials are generated when nothing is configured. Relative to the project directory.
	 * Changing it does not move credentials generated before: clear the signing settings to generate a new set here.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Signing", meta = (RelativeToGameDir))
	FDirectoryPath GeneratedCredentialDirectory;

	UProvenanceSettingsPerUserC2PA()
	{
		GeneratedCredentialDirectory.Path = TEXT("Saved/Provenance");
	}
};
