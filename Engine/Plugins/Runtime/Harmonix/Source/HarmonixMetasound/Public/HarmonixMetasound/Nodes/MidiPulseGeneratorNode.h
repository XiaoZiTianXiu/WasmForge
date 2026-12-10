// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetasoundNodeInterface.h"

#include "HarmonixMetasound/Common.h"

namespace HarmonixMetasound::Nodes::MidiPulseGeneratorNode
{
	const HARMONIXMETASOUND_API Metasound::FNodeClassName& GetClassName();
	HARMONIXMETASOUND_API int32 GetCurrentMajorVersion();

	namespace Inputs
	{
		DECLARE_METASOUND_PARAM_ALIAS(MidiClock);
		DECLARE_METASOUND_PARAM_EXTERN(DutyCycle);
		DECLARE_METASOUND_PARAM_EXTERN(Interval);
		DECLARE_METASOUND_PARAM_EXTERN(IntervalMultiplier);
		DECLARE_METASOUND_PARAM_EXTERN(Offset);
		DECLARE_METASOUND_PARAM_EXTERN(OffsetMultiplier);
		DECLARE_METASOUND_PARAM_ALIAS(MidiTrack);
		DECLARE_METASOUND_PARAM_ALIAS(MidiChannel);
		DECLARE_METASOUND_PARAM_EXTERN(MidiNoteNumber);
		DECLARE_METASOUND_PARAM_EXTERN(MidiVelocity);
	}

	namespace Outputs
	{
		DECLARE_METASOUND_PARAM_ALIAS(MidiStream);
	}
}