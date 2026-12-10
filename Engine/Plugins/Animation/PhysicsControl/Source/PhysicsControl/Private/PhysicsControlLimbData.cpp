// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PhysicsControlLimbData.h"

//======================================================================================================================

#include UE_INLINE_GENERATED_CPP_BY_NAME(PhysicsControlLimbData)
FPhysicsControlCharacterSetupData& FPhysicsControlCharacterSetupData::operator+=(
	const FPhysicsControlCharacterSetupData& Other)
{
	LimbSetupData += Other.LimbSetupData;
	DefaultWorldSpaceControlData = Other.DefaultWorldSpaceControlData;
	DefaultParentSpaceControlData = Other.DefaultParentSpaceControlData;
	DefaultBodyModifierData = Other.DefaultBodyModifierData;
	return *this;
}

