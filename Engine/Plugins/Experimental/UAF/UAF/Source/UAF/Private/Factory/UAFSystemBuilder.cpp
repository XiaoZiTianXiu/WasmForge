// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factory/UAFSystemBuilder.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFSystemBuilder)

uint64 FUAFSystemBuilder::GetKey() const
{
	if (CachedKey == UE::UAF::ISystemBuilder::InvalidKey)
	{
		CachedKey = RecalculateKey();
	}
	return CachedKey;
}
