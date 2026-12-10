// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "NetSerializerConfig.generated.h"

enum class ENetSerializerConfigTraits : uint32
{
	None = 0,
	NeedDestruction = 1 << 0,
};
ENUM_CLASS_FLAGS(ENetSerializerConfigTraits);

USTRUCT()
struct FNetSerializerConfig
{
	GENERATED_BODY()

	FNetSerializerConfig()
	: ConfigTraits(ENetSerializerConfigTraits::None)
	{}

	IRISCORE_API virtual ~FNetSerializerConfig();

	ENetSerializerConfigTraits ConfigTraits;
};
