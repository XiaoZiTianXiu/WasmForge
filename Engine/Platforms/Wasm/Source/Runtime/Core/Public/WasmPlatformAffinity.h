// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Browsers expose no thread affinity or priority; every mask is the generic one.

#pragma once

#include "GenericPlatform/GenericPlatformAffinity.h" // IWYU pragma: export

typedef FGenericPlatformAffinity FPlatformAffinityBase;
