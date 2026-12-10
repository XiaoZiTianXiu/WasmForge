// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NetSerializer.h"
#include "PackedIntNetSerializers.generated.h"

USTRUCT()
struct FPackedInt64NetSerializerConfig : public FNetSerializerConfig
{
	GENERATED_BODY()
};

USTRUCT()
struct FPackedUint64NetSerializerConfig : public FNetSerializerConfig
{
	GENERATED_BODY()
};

USTRUCT()
struct FPackedInt32NetSerializerConfig : public FNetSerializerConfig
{
	GENERATED_BODY()
};

USTRUCT()
struct FPackedUint32NetSerializerConfig : public FNetSerializerConfig
{
	GENERATED_BODY()
};

namespace UE::Net
{

UE_NET_DECLARE_SERIALIZER(FPackedInt64NetSerializer, IRISCORE_API);
UE_NET_DECLARE_SERIALIZER(FPackedUint64NetSerializer, IRISCORE_API);
UE_NET_DECLARE_SERIALIZER(FPackedInt32NetSerializer, IRISCORE_API);
UE_NET_DECLARE_SERIALIZER(FPackedUint32NetSerializer, IRISCORE_API);

}
