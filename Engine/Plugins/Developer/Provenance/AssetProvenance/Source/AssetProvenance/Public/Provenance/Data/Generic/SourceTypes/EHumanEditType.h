// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "EHumanEditType.generated.h"

/**
 * How an edit was performed when no generative model was involved.
 *
 * A human starts both of these - what separates them is whether a person or an algorithm did the work. @see
 * EGenerativeEditType for edits a model performed, which a human also starts.
 *
 * Reflected, and so at global scope with the plugin's name on it, because UHT has no support for a reflected type inside
 * a namespace. Reflection is what lets a recorded action carry one of these: a UENUM archives the value's *name*, so
 * reordering these cannot silently remap what was already recorded. Use the alias below, not this name.
 */
UENUM()
enum class EAssetProvenance_HumanEditType : uint8
{
	/**
	 * Augmentation, correction or enhancement by one or more humans using non-generative tools
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/humanEdits
	 */
	ManualTools,

	/**
	 * Modification or correction by algorithm without changing the main content of the media, initiated or configured by a human, such as sharpening
	 * or applying noise reduction
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/algorithmicallyEnhanced
	 */
	AlgorithmicPass,

	/** Hidden because it is a bound to iterate to rather than a value anything can be, and reflection would otherwise offer it. */
	Count UMETA(Hidden)
};

namespace UE::AssetProvenance
{
using EHumanEditType = EAssetProvenance_HumanEditType;
}
