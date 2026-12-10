// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Misc/Optional.h"

/**
 * Color description of a coded stream, as ITU-T H.273 code points.
 */
struct FTmvMediaCodecColorDescription
{
	/** Color primaries, e.g. 1 for BT.709. */
	uint8 ColorPrimaries = 2;

	/** Transfer characteristics, e.g. 1 for BT.709. */
	uint8 TransferCharacteristics = 2;

	/** Matrix coefficients, e.g. 1 for BT.709. */
	uint8 MatrixCoefficients = 2;

	/** Whether the samples use the full range rather than the limited (studio) range. */
	bool bFullRange = false;
};

/**
 * What a decoder needs to know about a coded stream before its first access unit, independent of the container.
 * A muxer frames it the way its container's binding for the codec requires.
 */
struct FTmvMediaCodecConfiguration
{
	/** The codec's decoder configuration record without container framing. */
	TArray<uint8> DecoderConfigurationRecord;

	/** Color description of the stream, if the codec signals one. */
	TOptional<FTmvMediaCodecColorDescription> ColorDescription;
};
