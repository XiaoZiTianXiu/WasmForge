// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreTypes.h"

namespace Harmonix
{
	enum class ETransportRequest : uint8
	{
		None,
		Play,
		Pause,
		Continue,
		Stop,
		Seek
	};
}
