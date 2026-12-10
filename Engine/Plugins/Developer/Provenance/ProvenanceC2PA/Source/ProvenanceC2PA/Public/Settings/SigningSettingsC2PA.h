// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "C2pa/Format/ESigningAlgorithmC2PA.h"
#include "Containers/UnrealString.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPath.h"
#include "SigningSettingsC2PA.generated.h"

/**
 * Everything the C2PA library needs to build a signer.
 *
 * Separate from the settings object that holds it so that code doing the signing can be handed the values alone,
 * without reaching for the settings object and picking up whatever else lands there later.
 */
// Exported because a USTRUCT without an API macro gets NO_API on StaticStruct, which reflection from another module needs.
USTRUCT()
struct PROVENANCEC2PA_API FSigningSettingsC2PA
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Signing")
	ESigningAlgorithmC2PA Algorithm = ESigningAlgorithmC2PA::Es256;

	/** PEM file holding the public certificate chain to sign with. Relative paths are relative to the project directory. */
	UPROPERTY(EditAnywhere, Category = "Signing", meta = (FilePathFilter = "pem", RelativeToGameDir))
	FFilePath CertificateChainFile;

	/** PEM file holding the private key that matches CertificateChainFile. Relative paths are relative to the project directory. */
	UPROPERTY(EditAnywhere, Category = "Signing", meta = (FilePathFilter = "key", RelativeToGameDir))
	FFilePath PrivateKeyFile;

	/**
	 * RFC 3161 time server that countersigns the signature, so it can be shown when it was made and not only that it
	 * was. Leave empty to keep signing off the network.
	 */
	UPROPERTY(EditAnywhere, Category = "Signing")
	FString TimestampAuthorityUrl;
};
