// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Build.h"

#if WITH_AUTOMATION_WORKER

#include "Containers/Array.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

namespace UE::ProvenanceC2PA::TestInterface
{
/** One entry of the failure list in a C2PA validation report. */
struct FValidationFailureItem
{
	/** The C2PA status code, e.g. assertion.dataHash.mismatch. */
	FString Code;

	/** The JUMBF URI of what failed, e.g. self#jumbf=/c2pa/urn:c2pa:.../c2pa.signature. */
	FString Url;

	FString Explanation;

	bool operator==(const FValidationFailureItem&) const = default;
};

/** The failures reported for one manifest. */
struct FManifestValidationResult
{
	/** The manifest's label, e.g. urn:c2pa:... */
	FString ManifestLabel;

	TArray<FValidationFailureItem> Failures;
};

struct FProvenanceValidationResult
{
	/** Only manifests with a validation report. A manifest whose report has no failures has an empty Failures array. */
	TArray<FManifestValidationResult> Manifests;
};

/**
 * Reads the provenance embedded in a content file with verification on, and collects the failures of every validation
 * report the store holds.
 *
 * That is the active manifest's report and the report each ingredient carries for its own manifest. An ingredient's
 * report was recorded when the ingredient was added, so it holds failures found then.
 *
 * @param InFilePath The format is taken from its extension.
 * @return Unset if the file could not be read or carries no manifest store.
 */
PROVENANCEC2PA_API TOptional<FProvenanceValidationResult> ValidateProvenanceData(FStringView InFilePath);
}

#endif // WITH_AUTOMATION_WORKER
