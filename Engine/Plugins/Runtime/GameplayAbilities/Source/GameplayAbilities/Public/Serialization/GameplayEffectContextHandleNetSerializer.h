// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/Serialization/PolymorphicNetSerializer.h"
#include "GameplayEffectContextHandleNetSerializer.generated.h"

USTRUCT()
struct FGameplayEffectContextHandleNetSerializerConfig : public FPolymorphicStructNetSerializerConfig
{
	GENERATED_BODY()
};

void InitGameplayEffectContextHandleNetSerializerTypeCache();

namespace UE::Net
{

UE_NET_DECLARE_SERIALIZER(FGameplayEffectContextHandleNetSerializer, GAMEPLAYABILITIES_API);

}