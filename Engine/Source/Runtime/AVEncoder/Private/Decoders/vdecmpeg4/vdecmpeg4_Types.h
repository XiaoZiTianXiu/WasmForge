// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include <CoreMinimal.h>

// Map M4CHECK() to check().
// This is done to easily disable all checking in a debug build at this location here if necessary.
#define M4CHECK check
#define M4CHECKF checkf
