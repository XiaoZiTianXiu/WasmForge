// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "ContextSettingsC2PA.generated.h"

/** Settings applied to context the C2PA library is called through. */
USTRUCT()
struct PROVENANCEC2PA_API FProvenanceC2PA_ContextSettings
{
	GENERATED_BODY()

	/**
	 * Re-verifies each manifest right after signing it, so a malformed one fails the signing instead of being written.
	 * Maps to verify.verify_after_sign setting.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Context")
	bool bVerifyAfterSign = true;

	/**
	 * Checks the certificate chain of each verified manifest's signer against the user's trust anchors.
	 * Maps to verify.verify_trust setting. 
	 * @see FProvenanceC2PA_TrustSettings
	 */
	UPROPERTY(EditAnywhere, config, Category = "Context")
	bool bVerifyTrust = true;
};

namespace UE::ProvenanceC2PA
{
using FContextSettings = FProvenanceC2PA_ContextSettings;
}
