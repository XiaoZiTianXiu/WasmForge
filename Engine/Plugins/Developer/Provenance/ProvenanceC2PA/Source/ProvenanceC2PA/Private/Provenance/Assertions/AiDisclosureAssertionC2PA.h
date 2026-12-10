// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

/**
 * The specification's machine-readable AI transparency assertion, as Unreal writes it.
 *
 * New in version 2.4 of the specification, and unimplemented by the library: there is no typed support for it anywhere in
 * the SDK, so it is written as an assertion of arbitrary shape through a definition rewrite. Nothing in the validation
 * chapter mentions it either, so it is carried and hashed like any other assertion and no rule reads it.
 *
 * It complements what an action already says rather than replacing it. An action's digitalSourceType states that a model
 * performed the work; this states *which* model, and how closely a person watched it - two things no field of an action
 * can carry.
 */
namespace UE::ProvenanceC2PA::AiDisclosureAssertion
{
/**
 * @return The disclosure as the assertion's body.
 *
 * The body *is* the disclosure map, with no wrapper and no array, so one assertion describes exactly one model.
 */
TSharedRef<FJsonObject> MakeAiDisclosureObject(const AssetProvenance::FAIUsageDisclosure& InDisclosure);

/**
 * @return What the assertion body discloses, or unset if it discloses nothing this can read.
 *
 * modelType is not read back. It is required, so it is always there, but we only ever write the generic value and there
 * is nowhere for a caller to put it - the field says what framework a model was built with, which is not what a
 * disclosure is asked for.
 *
 * A body stating no oversight level at all reads back as Unstated, since the specification makes the field optional and a
 * disclosure naming only its model is still worth having. One stating a level nothing recognises fails the read instead:
 * the set is closed, and reporting an unfamiliar answer as no answer would erase the difference.
 */
TOptional<AssetProvenance::FAIUsageDisclosure> ReadAiDisclosure(const FJsonObject& InData);
}

#endif // WITH_C2PA
