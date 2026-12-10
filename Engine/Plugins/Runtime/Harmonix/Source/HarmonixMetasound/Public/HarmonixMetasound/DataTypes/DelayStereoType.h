// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetasoundEnumRegistrationMacro.h"
#include "HarmonixDsp/Effects/Settings/DelaySettings.h"

namespace Metasound
{
	DECLARE_METASOUND_ENUM(
		EDelayStereoType,
		EDelayStereoType::Default,
		HARMONIXMETASOUND_API,
		FEnumDelayStereoType,
		FEnumDelayStereoTypeInfo,
		FEnumDelayStereoTypeReadReference,
		FEnumDelayStereoTypeWriteReference);
}
