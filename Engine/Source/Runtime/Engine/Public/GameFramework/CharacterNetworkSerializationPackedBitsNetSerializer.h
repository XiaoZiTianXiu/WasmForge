// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/Serialization/NetSerializer.h"
#include "CharacterNetworkSerializationPackedBitsNetSerializer.generated.h"

USTRUCT()
struct FCharacterNetworkSerializationPackedBitsNetSerializerConfig : public FNetSerializerConfig
{
	GENERATED_BODY()

	// Value used to sanity check incoming data so that we do not over-allocate dynamic memory
	UPROPERTY()
	uint32 MaxAllowedDataBits = 8192; 
};

namespace UE::Net
{

UE_NET_DECLARE_SERIALIZER(FCharacterNetworkSerializationPackedBitsNetSerializer, ENGINE_API);

}
