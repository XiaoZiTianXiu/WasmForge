// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "MetasoundChannelAgnosticType.h"

#include "MetasoundChannelAgnosticAutoTypes.generated.h"

#define UE_API METASOUNDFRONTEND_API

UENUM()
enum class EMetasoundChannelAgnosticSourceFormatChooser : uint8
{
	Auto,
	Custom
};

UENUM()
enum class EMetasoundChannelAgnosticNodeFormatChooser : uint8
{
	Auto,
	Source,
	Custom
};

#undef UE_API 