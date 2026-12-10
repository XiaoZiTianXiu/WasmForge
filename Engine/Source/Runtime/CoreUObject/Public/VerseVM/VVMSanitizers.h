// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#if defined(__clang__) || defined(__GNUC__)
#define V_NO_SANITIZE_ADDRESS __attribute__((no_sanitize_address))
#else
#define V_NO_SANITIZE_ADDRESS
#endif

#endif // WITH_VERSE_VM
