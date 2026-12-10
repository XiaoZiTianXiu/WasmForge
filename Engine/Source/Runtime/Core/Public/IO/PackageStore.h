// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// HEADER_UNIT_SKIP - Deprecated

#include "CoreTypes.h"

UE_DEPRECATED_HEADER(5.6, "PackageStore has moved from Core to CoreUObject. #include 'Serialization/PackageStore.h' instead of 'IO/PackageStore.h'. Attempting to automatically include the correct one, but if the include fails, add a dependency on CoreUObject in your .Build.cs file, and update your include line.")

#include "Serialization/PackageStore.h"
