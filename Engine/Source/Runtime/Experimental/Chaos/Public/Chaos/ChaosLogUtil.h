// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Core.h"
#include "Chaos/ChaosCoreLogUtil.h"
#include "Chaos/Particle/ObjectState.h"
#include "Containers/UnrealString.h"

class FString;

namespace Chaos
{
	CHAOS_API FString ToString(const EObjectStateType ObjectState);
}