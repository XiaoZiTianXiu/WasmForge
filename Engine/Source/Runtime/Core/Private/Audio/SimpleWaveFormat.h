// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "HAL/Platform.h"

namespace Audio
{
	// Local definition so we don't depend on platform includes.
	enum EFormatType { IEEE_FLOAT = 0x3 }; // WAVE_FORMAT_IEEE_FLOAT
	struct FWaveFormatEx
	{
		uint16	FormatTag;
		uint16	NumChannels;
		uint32	NumSamplesPerSec;
		uint32	AverageBytesPerSec;
		uint16	BlockAlign;
		uint16	NumBitsPerSample;
		uint16	Size;
	};

}