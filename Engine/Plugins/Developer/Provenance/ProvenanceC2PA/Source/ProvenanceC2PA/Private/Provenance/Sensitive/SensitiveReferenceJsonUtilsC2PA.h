// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Sensitive/SensitiveReferenceC2PA.h"
#include "Provenance/Sensitive/SensitiveReferenceIndexC2PA.h"
#include "Sensitivity/Data/SensitiveURL.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

/** The assertions that stand in for sensitive values in a manifest, and the links that name them. */
namespace UE::ProvenanceC2PA::SensitiveReferenceJsonUtils
{
/**
 * @return How an action or an ingredient names the external reference InIndex: the joined label, e.g.
 * c2pa.external-reference__1. The definition states the same identity as the base label beside `"instance": InIndex`.
 */
FString MakeReferenceLabel(FSensitiveReferenceIndexC2PA InIndex);

/**
 * @return The data of the external reference assertion for InReference.
 *
 * The hash is written as an array of byte values, which reaches the claim as a CBOR array rather than the byte string
 * the specification asks for: the C FFI cannot write a byte string. No `size`, which would reveal the value's length.
 */
TSharedRef<FJsonObject> MakeReferenceData(const FSensitiveReferenceC2PA& InReference);

/** @return The data of the sensitive data assertion, holding InContextData as struct text. */
TSharedRef<FJsonObject> MakeContextDataJson(const FInstancedStruct& InContextData);

/** @return Every external reference to a sensitive value InManifest holds. External references of other kinds are skipped. */
TArray<FSensitiveReferenceC2PA> ReadReferences(const FJsonObject& InManifest);

/** @return The context data InManifest's sensitive data assertion holds, or an invalid struct if it holds none. */
FInstancedStruct ReadContextData(const FJsonObject& InManifest);

/**
 * @return Where the custom data the link in InOwner names is stored, keyed by the identifier it was recorded under.
 * @param InOwner An action's `parameters` or an ingredient's `metadata`.
 */
TMap<FString, AssetProvenance::Sensitivity::FSensitiveURL> ReadCustomDataUrls(const FJsonObject& InManifest, const FJsonObject& InOwner);

/** @return Where the prompt the link in InPromptIngredient names is stored. Unset without a link, or if the link names no valid prompt reference. */
TOptional<AssetProvenance::Sensitivity::FSensitiveURL> ReadPromptUrl(const FJsonObject& InManifest, const FJsonObject& InPromptIngredient);
}

#endif // WITH_C2PA
