// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "HAL/Platform.h"

namespace UE::ProvenanceC2PA
{
/**
 * How an ingredient relates to the asset referencing it, as a manifest states it.
 *
 * Not part of the API a caller sees: which relationship an ingredient has follows from the action naming it, so nobody
 * outside gets to choose one and the two can never disagree. This is the choice that has already been made, on its way
 * into the manifest.
 *
 * The relationship saying that an asset *continues* another one's provenance is absent, and written out literally where
 * it is needed. Only importing and signing produce it, only one of it is allowed per manifest, and no action a caller can
 * record may name an ingredient carrying it - so it has nothing in common with these two beyond the field it goes in.
 */
enum class EIngredientRelationshipC2PA : uint8
{
	/** The asset is composed of the ingredient: the ingredient is present in the result. Obliges a c2pa.placed action. */
	ComponentOf,

	/**
	 * The ingredient went into producing the asset without ending up in it, such as a prompt handed to a model.
	 *
	 * Obliges no action at all, which is why the reference from the action that consumed it is the only thing tying the
	 * two together and why nothing generates it for us.
	 */
	InputTo,

	Count
};
}

#endif // WITH_C2PA
