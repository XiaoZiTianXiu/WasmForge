// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "EPlacedSourceType.generated.h"

/**
 * Who or what placed an ingredient into the asset.
 *
 * A vocabulary of its own rather than the one edits use, because it describes an act that *adds* content. The value
 * edits have for an algorithmic pass means modification that leaves the main content unchanged, which a placement never
 * does, and the value for a composite of generated elements is the one a placement most often needs.
 *
 * Note this describes the placing, not the thing placed. What an ingredient is stays in the ingredient's own provenance,
 * and restating it here would claim our act was generative when it was not.
 *
 * Reflected, and so at global scope with the plugin's name on it, because UHT has no support for a reflected type inside
 * a namespace. Reflection is what lets a recorded action carry one of these: a UENUM archives the value's *name*, so
 * reordering these cannot silently remap what was already recorded. Use the alias below, not this name.
 */
UENUM()
enum class EAssetProvenance_PlacedSourceType : uint8
{
	/**
	 * A person placed it, so nothing is recorded about how the work was performed.
	 *
	 * There is no generative involvement to disclose, and a manifest states this only when there is - the same reason a
	 * format conversion says nothing about it either. A recorded placement still has to be able to say it, since the
	 * absence in the manifest is what carries the meaning.
	 */
	Human,

	/**
	 * Augmentation, correction or enhancement using a Generative AI model, such as with inpainting or outpainting operations
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/compositeWithTrainedAlgorithmicMedia
	 *
	 * For a model that placed the ingredient and adapted it as it went, such as matching its lighting to the asset.
	 */
	GenerativeInPlace,

	/**
	 * Mix or composite of several elements, at least one of which is Generative AI
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/compositeSynthetic
	 *
	 * For a model that assembled the ingredient into the asset without altering it.
	 */
	GenerativeElement,

	/** Hidden because it is a bound to iterate to rather than a value anything can be, and reflection would otherwise offer it. */
	Count UMETA(Hidden)
};

namespace UE::AssetProvenance
{
using EPlacedSourceType = EAssetProvenance_PlacedSourceType;
}
