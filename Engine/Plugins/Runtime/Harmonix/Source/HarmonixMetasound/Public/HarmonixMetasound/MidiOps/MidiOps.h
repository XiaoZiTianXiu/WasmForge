// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"

DECLARE_LOG_CATEGORY_EXTERN(LogHarmonixMidiOps, Log, All)

namespace Harmonix::Midi::Ops
{
	using FMidiTrackIndex = uint16;
	
	constexpr uint16 AllChannelsOn = 0xffff;
	constexpr uint16 AllChannelsOff = 0;
	
	/**
	 * Get a bitmask from a MIDI channel number (e.g. for use when creating a bitfield for disabling/enabling channels)
	 * @param MidiChannel The MIDI channel (1-16, or 0 for all)
	 * @return The bitmask for the channel(s)
	 */
	uint16 MidiChannelToBitmask(uint8 MidiChannel);
}
