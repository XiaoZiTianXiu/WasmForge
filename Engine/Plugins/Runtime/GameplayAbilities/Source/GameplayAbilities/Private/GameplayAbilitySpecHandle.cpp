// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayAbilitySpecHandle.h"

#include <atomic>

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameplayAbilitySpecHandle)

// ----------------------------------------------------

void FGameplayAbilitySpecHandle::GenerateNewHandle()
{
	// Must be in C++ to avoid duplicate statics across translation units. All known callers are on
	// the game thread. The increment runs inside UE_AUTORTFM_OPEN within GenerateFromCounter,
	// so this is also safe to invoke from inside an AutoRTFM transaction.
	static std::atomic<uint64> GHandle{ 0 };
	GenerateFromCounter(GHandle);
}
