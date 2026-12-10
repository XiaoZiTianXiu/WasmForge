// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#ifndef WITH_SPATIAL_READINESS_DESCRIPTIONS
#define WITH_SPATIAL_READINESS_DESCRIPTIONS (!(UE_BUILD_SHIPPING || UE_BUILD_TEST))
#endif

#ifndef WITH_SPATIAL_READINESS_CVD
#define WITH_SPATIAL_READINESS_CVD (!(UE_BUILD_SHIPPING || UE_BUILD_TEST))
#endif

