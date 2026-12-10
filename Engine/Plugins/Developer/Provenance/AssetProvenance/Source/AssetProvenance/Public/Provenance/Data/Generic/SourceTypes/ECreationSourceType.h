// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "ECreationSourceType.generated.h"

/**
 * How an asset that was not generated came to be.
 *
 * Generative creation is deliberately absent. Saying a model created the asset without saying which model, or whether
 * anybody checked what it produced, is a claim with nothing behind it - so that claim is reachable only through
 * IProvenanceStandard::CreateNewByAI, which carries the disclosure with it.
 *
 * Reflected, and so at global scope with the plugin's name on it, because UHT has no support for a reflected type inside
 * a namespace. Reflection is what lets a recorded action carry one of these: a UENUM archives the value's *name*, so
 * reordering these cannot silently remap what was already recorded. Use the alias below, not this name.
 */
UENUM()
enum class EAssetProvenance_CreationSourceType : uint8
{
	/**
	 * Media created by a human using non-generative tools
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/digitalCreation
	 */
	Human,

	/**
	 * Digital capture sampled from real life
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/digitalCapture
	 */
	DigitalCapture,

	/**
	 * The media is the result of capturing multiple frames from a real-life source using a digital camera or digital recording device, then
	 * automatically merging them into a single frame using digital signal processing techniques and/or non-generative AI.
	 * Includes High Dynamic Range (HDR) processing common in smartphone camera apps.
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/computationalCapture
	 */
	ComputationalCapture,

	/**
	 * Media created purely by an algorithm not based on any sampled training data, e.g. an image created by software using a mathematical formula
	 * @see http://cv.iptc.org/newscodes/digitalsourcetype/algorithmicMedia
	 */
	PureAlgorithmicMedia,

	/** Hidden because it is a bound to iterate to rather than a value anything can be, and reflection would otherwise offer it. */
	Count UMETA(Hidden)
};

namespace UE::AssetProvenance
{
using ECreationSourceType = EAssetProvenance_CreationSourceType;
}
