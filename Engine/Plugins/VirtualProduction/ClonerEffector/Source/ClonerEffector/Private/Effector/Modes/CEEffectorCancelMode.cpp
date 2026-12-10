// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Effector/Modes/CEEffectorCancelMode.h"

#include "Effector/Effects/CEEffectorDelayEffect.h"
#include "Effector/Effects/CEEffectorForceEffect.h"

bool UCEEffectorCancelMode::IsEffectSupported(TSubclassOf<UCEEffectorEffectBase> InEffectClass) const
{
	return !(InEffectClass->IsChildOf<UCEEffectorDelayEffect>() || InEffectClass->IsChildOf<UCEEffectorForceEffect>());
}
