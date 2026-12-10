// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetasoundNodeInterface.h"

#include "HarmonixMetasound/Common.h"

namespace HarmonixMetasound::Nodes::BarBeatToSeekTarget
{
	HARMONIXMETASOUND_API const Metasound::FNodeClassName& GetClassName();
	HARMONIXMETASOUND_API int32 GetCurrentMajorVersion();
	
	namespace  Inputs
	{
		DECLARE_METASOUND_PARAM_ALIAS(Bar);
		DECLARE_METASOUND_PARAM_ALIAS(Beat);
	}

	namespace Outputs
	{
		DECLARE_METASOUND_PARAM_ALIAS(SeekTarget);
	}
}

namespace HarmonixMetasound::Nodes::MusicTimeStampToSeekTarget
{
	HARMONIXMETASOUND_API const Metasound::FNodeClassName& GetClassName();
	HARMONIXMETASOUND_API int32 GetCurrentMajorVersion();
	
	namespace  Inputs
	{
		DECLARE_METASOUND_PARAM_EXTERN(MusicTimestamp);
	}

	namespace Outputs
	{
		DECLARE_METASOUND_PARAM_ALIAS(SeekTarget);
	}
}

namespace HarmonixMetasound::Nodes::TimeMsToSeekTarget
{
	HARMONIXMETASOUND_API const Metasound::FNodeClassName& GetClassName();
	HARMONIXMETASOUND_API int32 GetCurrentMajorVersion();
	
	namespace  Inputs
	{
		DECLARE_METASOUND_PARAM_EXTERN(TimeMs);
	}

	namespace Outputs
	{
		DECLARE_METASOUND_PARAM_ALIAS(SeekTarget);
	}
}