// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Provenance/Data/Generic/AI/EHumanOversightLevel.h"
#include "UObject/ObjectMacros.h"

#include "RecordedDisclosure.generated.h"

/**
 * What is disclosed about a model's part in the asset - a reflected mirror of UE::AssetProvenance::FAIUsageDisclosure.
 *
 * Held once per distinct disclosure rather than once per action, because the specification records it as a statement
 * about the content rather than as part of any one action. Two that compare equal are one record, which is what the
 * equality below is for: it replaces production's read-the-store-to-find-a-free-label with a search of an array.
 *
 * A record's position in FManifestHistory::Disclosures is its identity. Position zero is written under the bare
 * `c2pa.ai-disclosure` label and position N beside `"instance": N`, and an action naming it uses the joined
 * `c2pa.ai-disclosure__N` spelling. @see ManifestFromHistory for why the two spellings are not interchangeable.
 *
 * A mirror only because the public struct is namespaced and so cannot be reflected; the fields are the same ones. At
 * global scope with the plugin's name on it for the same reason. Use the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_RecordedDisclosure
{
	GENERATED_BODY()

	/** What the model is called, for a person to read. Empty where the caller left it so. */
	UPROPERTY()
	FString ModelName;

	/** Names the exact model, ideally in a form something else could resolve. Empty where the caller left it so. */
	UPROPERTY()
	FString ModelIdentifier;

	/** How much a person was involved, or Unstated where the caller did not say. */
	UPROPERTY()
	EAssetProvenance_HumanOversightLevel Oversight = EAssetProvenance_HumanOversightLevel::Unstated;

	friend bool operator==(const FProvenanceC2PA_RecordedDisclosure& InLeft, const FProvenanceC2PA_RecordedDisclosure& InRight)
	{
		return InLeft.ModelName == InRight.ModelName
			&& InLeft.ModelIdentifier == InRight.ModelIdentifier
			&& InLeft.Oversight == InRight.Oversight;
	}
};

namespace UE::ProvenanceC2PA
{
using FRecordedDisclosure = FProvenanceC2PA_RecordedDisclosure;
}
