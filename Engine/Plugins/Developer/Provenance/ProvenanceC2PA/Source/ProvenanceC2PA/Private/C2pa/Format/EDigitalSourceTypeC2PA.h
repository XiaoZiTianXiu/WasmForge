// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "HAL/Platform.h"

namespace UE::ProvenanceC2PA
{
/**
 * How the work an action records was performed, as a manifest states it.
 *
 * Not part of the API a caller sees, in either direction. Recording draws on one of several narrow vocabularies, each
 * offering only what is true of the action being recorded; reading hands back the same vocabulary the writing side
 * would have used. This is the single set of values in between, which exists so that the IRIs are written down once.
 *
 * @see DigitalSourceTypeUtils, which is the only thing that should name these.
 */
enum class EDigitalSourceTypeC2PA : uint8
{
	/** @see http://cv.iptc.org/newscodes/digitalsourcetype/digitalCreation */
	DigitalCreation,

	/** @see http://cv.iptc.org/newscodes/digitalsourcetype/digitalCapture */
	DigitalCapture,

	/** @see http://cv.iptc.org/newscodes/digitalsourcetype/computationalCapture */
	ComputationalCapture,

	/** @see http://cv.iptc.org/newscodes/digitalsourcetype/algorithmicMedia */
	AlgorithmicMedia,

	/** @see http://cv.iptc.org/newscodes/digitalsourcetype/trainedAlgorithmicMedia */
	TrainedAlgorithmicMedia,

	/** @see http://cv.iptc.org/newscodes/digitalsourcetype/humanEdits */
	HumanEdits,

	/** @see http://cv.iptc.org/newscodes/digitalsourcetype/algorithmicallyEnhanced */
	AlgorithmicallyEnhanced,

	/** @see http://cv.iptc.org/newscodes/digitalsourcetype/compositeWithTrainedAlgorithmicMedia */
	CompositeWithTrainedAlgorithmicMedia,

	/** @see http://cv.iptc.org/newscodes/digitalsourcetype/compositeSynthetic */
	CompositeSynthetic,

	/**
	 * The action states a value this build does not know.
	 *
	 * Expected rather than exceptional: the vocabulary is IPTC's and grows independently of Unreal, and a manifest may
	 * have been written by anything. Nothing a caller records maps here, so it is only ever produced by reading.
	 */
	Other,

	Count
};
}

#endif // WITH_C2PA
