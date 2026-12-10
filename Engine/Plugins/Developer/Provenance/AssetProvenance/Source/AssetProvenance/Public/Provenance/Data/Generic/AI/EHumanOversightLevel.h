// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "EHumanOversightLevel.generated.h"

/**
 * How much a human was involved in what a generative model produced.
 *
 * Deliberately separate from how the work was performed. Whether a model did the work and whether a person checked the
 * result are different questions, and answering one does not answer the other - a model can produce the whole asset
 * under close review, or make one small edit that nobody looked at. @see EGenerativeEditType for the other axis.
 *
 * Reflected, and so at global scope with the plugin's name on it, because UHT has no support for a reflected type inside
 * a namespace. Reflection is what lets a recorded action carry one of these: a UENUM archives the value's *name*, so
 * reordering these cannot silently remap what was already recorded. Use the alias below, not this name.
 */
UENUM()
enum class EAssetProvenance_HumanOversightLevel : uint8
{
	/**
	 * Nothing was said about how much a person was involved.
	 *
	 * A value rather than an absence, because the specification makes both the profile carrying the level and the level
	 * itself optional - so a disclosure another tool wrote may name a model and say nothing about this, and one of ours has
	 * to be able to record that it was not said. First so that a default-constructed disclosure claims nothing.
	 *
	 * It has no spelling in the manifest: stating it is what the field's absence means. @see AiDisclosureAssertion.
	 */
	Unstated,

	/** Nobody looked at the output after the model produced it. */
	FullyAutonomous,

	/** A person wrote the prompt or configured the model, but did not approve what came back. */
	PromptGuided,

	/** A person reviewed the output and chose to keep it before it went anywhere. */
	HumanValidated,

	/** Hidden because it is a bound to iterate to rather than a value anything can be, and reflection would otherwise offer it. */
	Count UMETA(Hidden)
};

namespace UE::AssetProvenance
{
using EHumanOversightLevel = EAssetProvenance_HumanOversightLevel;
}
