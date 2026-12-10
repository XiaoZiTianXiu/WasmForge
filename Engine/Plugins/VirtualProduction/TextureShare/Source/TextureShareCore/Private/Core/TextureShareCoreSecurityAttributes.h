// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"

class FWindowsSecurityAttributesHelper;

enum class ETextureShareSecurityAttributesType : uint8
{
	Resource = 0,
	Event,

	COUNT
};

/**
 * Windows security descriptors for IPC
 */
class FTextureShareCoreSecurityAttributes
{
public:
	FTextureShareCoreSecurityAttributes();
	~FTextureShareCoreSecurityAttributes();

public:
	const void* GetSecurityAttributes(const ETextureShareSecurityAttributesType InType) const;

private:
	TUniquePtr<FWindowsSecurityAttributesHelper> SecurityAttributes[(uint8)ETextureShareSecurityAttributesType::COUNT];
};
