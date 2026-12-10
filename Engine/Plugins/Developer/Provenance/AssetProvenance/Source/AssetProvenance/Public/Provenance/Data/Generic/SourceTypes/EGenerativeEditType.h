// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "EGenerativeEditType.generated.h"

/**
 * What a generative model produced when it edited an asset.
 *
 * A human starting the edit does not enter into this. Every one of these is initiated by a person - what is being stated
 * is how much of the result the model is responsible for. @see EHumanOversightLevel for how closely that result was
 * checked, which is the separate question.
 *
 * Reflected, and so at global scope with the plugin's name on it, because UHT has no support for a reflected type inside
 * a namespace. Reflection is what lets a recorded action carry one of these: a UENUM archives the value's *name*, so
 * reordering these cannot silently remap what was already recorded. Use the alias below, not this name.
 */
UENUM()
enum class EAssetProvenance_GenerativeEditType : uint8
{
	/**
	 * Augmentation, correction or enhancement using a Generative AI model, such as with inpainting or outpainting operations
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/compositeWithTrainedAlgorithmicMedia
	 */
	AlteredExistingContent,

	/**
	 * Digital media created algorithmically using an Artificial Intelligence model trained on captured content
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/trainedAlgorithmicMedia
	 *
	 * For a pass that leaves nothing of what it started from, such as regenerating a whole texture from a prompt. The
	 * action is still an edit, because a manifest states what created the asset once and that has already been said -
	 * but what the pass produced is the model's work entirely, and the two are separate claims.
	 */
	RegeneratedWholeOutput,

	/**
	 * Mix or composite of several elements, at least one of which is Generative AI
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/compositeSynthetic
	 *
	 * For a pass that generated something and blended it in, rather than altering what was there.
	 */
	GeneratedCombinedElement,

	/** Hidden because it is a bound to iterate to rather than a value anything can be, and reflection would otherwise offer it. */
	Count UMETA(Hidden)
};

namespace UE::AssetProvenance
{
using EGenerativeEditType = EAssetProvenance_GenerativeEditType;
}
