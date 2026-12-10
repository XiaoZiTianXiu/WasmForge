// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::Net
{

NETCORE_API extern int32 CVar_ForceConnectionViewerPriority;
NETCORE_API extern bool bAutoRegisterReplicatedProperties;
NETCORE_API extern bool bEnsureForMissingProperties;
NETCORE_API extern bool bReplicateCustomDeltaPropertiesInRepIndexOrder;

}
