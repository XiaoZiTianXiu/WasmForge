// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class ITargetPlatform;

// Check if unversioned property serialization is configured to be used on target platform
COREUOBJECT_API bool CanUseUnversionedPropertySerialization(const ITargetPlatform* Target);
