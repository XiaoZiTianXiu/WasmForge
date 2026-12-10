// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetasoundNodeInterface.h"

#include "HarmonixMetasound/Common.h"

namespace HarmonixMetasound::Nodes::DjFilter
{
	const HARMONIXMETASOUND_API Metasound::FNodeClassName& GetClassName();
	
	namespace Inputs
	{
		DECLARE_METASOUND_PARAM_ALIAS(AudioMono);
		DECLARE_METASOUND_PARAM_EXTERN(Amount);
		DECLARE_METASOUND_PARAM_EXTERN(Resonance);
		DECLARE_METASOUND_PARAM_EXTERN(LowPassMinFrequency);
		DECLARE_METASOUND_PARAM_EXTERN(LowPassMaxFrequency);
		DECLARE_METASOUND_PARAM_EXTERN(HighPassMinFrequency);
		DECLARE_METASOUND_PARAM_EXTERN(HighPassMaxFrequency);
		DECLARE_METASOUND_PARAM_EXTERN(DeadZoneSize);
	}

	namespace Outputs
	{
		DECLARE_METASOUND_PARAM_ALIAS(AudioMono);
	}
}
