// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Core.h"


namespace Chaos
{
	enum class EObjectStateType : int8
	{
		Uninitialized = 0,
		Sleeping = 1,
		Kinematic = 2,
		Static = 3,
		Dynamic = 4,

		Count
	};
}