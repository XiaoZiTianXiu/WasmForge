// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/ObjectMacros.h"
#include "TrustSettingsC2PA.generated.h"

/** Decides which signers of a manifest are reported as trusted when it is read. */
USTRUCT()
struct PROVENANCEC2PA_API FProvenanceC2PA_TrustSettings
{
	GENERATED_BODY()

	/**
	 * PEM files holding the CA certificates to trust. A signer whose chain leads to one of them is reported as
	 * signingCredential.trusted, any other as signingCredential.untrusted. Relative paths are relative to the project
	 * directory.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Trust", meta = (FilePathFilter = "pem", RelativeToGameDir))
	TArray<FFilePath> TrustAnchorFiles;
};

namespace UE::ProvenanceC2PA
{
using FTrustSettings = FProvenanceC2PA_TrustSettings;
}
