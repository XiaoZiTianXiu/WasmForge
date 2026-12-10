// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/Serialization/NetSerializer.h"
#include "MinimalGameplayCueReplicationProxyNetSerializer.generated.h"

USTRUCT()
struct FMinimalGameplayCueReplicationProxyNetSerializerConfig : public FNetSerializerConfig
{
	GENERATED_BODY()
};

namespace UE::Net
{

UE_NET_DECLARE_SERIALIZER(FMinimalGameplayCueReplicationProxyNetSerializer, GAMEPLAYABILITIES_API);

}
